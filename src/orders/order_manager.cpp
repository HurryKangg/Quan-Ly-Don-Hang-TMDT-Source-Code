#include "../../include/order_manager.h"
#include <thread>
#include <atomic>
#include <mutex>
#include <set>
static std::atomic<bool> g_background_processing_running(false);
static std::mutex g_background_order_mutex;

typedef struct BackgroundStationState
{
	int occupied;
	Order order;
	int phase;
	int seconds_remaining;
} BackgroundStationState;

static BackgroundStationState g_background_stations[PACKING_STATION_COUNT];

static void clearOrderQueueNodesRuntime(OrderQueue *q)
{
	if (q == NULL)
		return;

	OrderNode *node = q->Head;
	while (node != NULL)
	{
		OrderNode *Next = node->Next;
		delete node;
		node = Next;
	}

	q->Head = NULL;
	q->Tail = NULL;
}

static int appendOrderTailRuntime(OrderQueue *q, const Order *order)
{
	if (q == NULL || order == NULL)
		return 0;

	OrderNode *node = createOrderNode(*order);
	if (node == NULL)
		return 0;

	if (q->Head == NULL)
	{
		q->Head = q->Tail = node;
	}
	else
	{
		q->Tail->Next = node;
		q->Tail = node;
	}

	return 1;
}

static void initBackgroundStations()
{
	for (int i = 0; i < PACKING_STATION_COUNT; i++)
	{
		g_background_stations[i].occupied = 0;
		g_background_stations[i].phase = 0;
		g_background_stations[i].seconds_remaining = 0;
	}
}

static void saveOrderStateSnapshotLocked(OrderQueue *pending_queue)
{
	OrderQueue snapshot;
	initOrderQueue(&snapshot);

	std::set<int> seen_ids;

	// Queue
	for (int i = 0; i < PACKING_STATION_COUNT; i++)
	{
		if (g_background_stations[i].occupied)
		{
			int id = g_background_stations[i].order.id;

			if (seen_ids.insert(id).second)
			{
				appendOrderTailRuntime(&snapshot, &g_background_stations[i].order);
			}
		}
	}

	// Stations
	for (OrderNode *node = pending_queue->Head; node != NULL; node = node->Next)
	{
		int id = node->Info.id;

		if (seen_ids.find(id) == seen_ids.end())
		{
			appendOrderTailRuntime(&snapshot, &node->Info);
		}
	}

	saveOrderQueueWithHistory("data/orders.txt", &snapshot);
	clearOrderQueueNodesRuntime(&snapshot);
}

static int removeOrderById(OrderQueue *q, int id, Order *out_order)
{
	if (q == NULL)
		return 0;

	OrderNode *prev = NULL;
	OrderNode *node = q->Head;
	while (node != NULL)
	{
		if (node->Info.id == id)
		{
			if (out_order != NULL)
			{
				*out_order = node->Info;
			}

			if (prev == NULL)
			{
				q->Head = node->Next;
			}
			else
			{
				prev->Next = node->Next;
			}

			if (node == q->Tail)
			{
				q->Tail = prev;
			}

			delete node;
			return 1;
		}

		prev = node;
		node = node->Next;
	}

	return 0;
}

static void sleepPhaseSeconds(int seconds)
{
	if (seconds > 0)
	{
		std::this_thread::sleep_for(std::chrono::seconds(seconds));
	}
}

static int dequeueOrderHeadRuntime(OrderQueue *q, Order *out_order)
{
	if (q == NULL || q->Head == NULL || out_order == NULL)
		return 0;

	OrderNode *node = q->Head;
	*out_order = node->Info;
	q->Head = node->Next;
	if (q->Head == NULL)
	{
		q->Tail = NULL;
	}

	delete node;
	return 1;
}

static const char *getPriorityText(PriorityLevel priority)
{
	if (priority == PRIORITY_EXPRESS)
		return "Express";
	if (priority == PRIORITY_VIP)
		return "VIP";
	return "Thuong";
}

static const char *getShippingMethodText(ShippingMethod method)
{
	if (method == SHIPPING_EXPRESS)
		return "Hoa toc";
	return "Tieu chuan";
}

static PriorityLevel mapTierToPriority(CustomerTier tier)
{
	if (tier == TIER_EXPRESS)
		return PRIORITY_EXPRESS;
	if (tier == TIER_VIP)
		return PRIORITY_VIP;
	return PRIORITY_NORMAL;
}

static int getProductIndexByName(const char *product_name)
{
	for (int i = 0; i < product_count; i++)
	{
		if (_stricmp(inventory[i].name, product_name) == 0)
		{
			return i;
		}
	}
	return -1;
}

static int getReservedQuantityInQueue(OrderQueue *q, const char *product_name)
{
	std::lock_guard<std::mutex> guard(g_background_order_mutex);

	int reserved = 0;
	OrderNode *node = q->Head;
	while (node != NULL)
	{
		if (_stricmp(node->Info.product_name, product_name) == 0)
		{
			reserved += node->Info.quantity;
		}
		node = node->Next;
	}
	return reserved;
}

static int generateNextOrderId(OrderQueue *q)
{
	std::lock_guard<std::mutex> guard(g_background_order_mutex);

	int max_id = 100;

	FILE *fi = fopen("data/orders.txt", "rt");
	if (fi != NULL)
	{
		char line[512];
		// Skip Header count line.
		if (fgets(line, sizeof(line), fi) != NULL)
		{
			while (fgets(line, sizeof(line), fi) != NULL)
			{
				int file_order_id = 0;
				if (sscanf(line, "%d,", &file_order_id) == 1 && file_order_id > max_id)
				{
					max_id = file_order_id;
				}
			}
		}
		fclose(fi);
	}

	OrderNode *node = q->Head;

	while (node != NULL)
	{
		if (node->Info.id > max_id)
		{
			max_id = node->Info.id;
		}
		node = node->Next;
	}

	return max_id + 1;
}

static int readTrimmedLine(const char *prompt, char *output, size_t output_size, const char *empty_message)
{
	printf("\n\t\t\t\t\t\t%s", prompt);
	fgets(output, (int)output_size, stdin);
	output[strcspn(output, "\n")] = '\0';
	trimString(output);

	if (strlen(output) == 0)
	{
		showErrorMessage(empty_message);
		return 0;
	}
	return 1;
}

static int resolveOrderCustomer(const char *customer_name, CustomerNode **out_customer_node, PriorityLevel *out_priority)
{
	*out_customer_node = findCustomerByName(&customer_list, customer_name);
	if (*out_customer_node == NULL)
	{
		setColor(4);
		printf("\n\t\t\t\t\t\t[!] Khong tim thay khach hang: %s", customer_name);
		setColor(7);
		return 0;
	}

	if (_stricmp((*out_customer_node)->Info.status, "Khoa") == 0)
	{
		setColor(4);
		printf("\n\t\t\t\t\t\t[!] Khach hang %s dang bi khoa, khong the tao don hang!", (*out_customer_node)->Info.name);
		setColor(7);
		return 0;
	}

	*out_priority = mapTierToPriority((*out_customer_node)->Info.tier);
	return 1;
}

static int resolveOrderProduct(const char *product_name, int *out_product_index)
{
	*out_product_index = getProductIndexByName(product_name);
	if (*out_product_index == -1)
	{
		setColor(4);
		printf("\n\t\t\t\t\t\t[!] Khong tim thay san pham: %s", product_name);
		setColor(7);
		return 0;
	}
	return 1;
}

static int readOrderQuantity(int *out_quantity)
{
	printf("\n\t\t\t\t\t\tNhap So Luong San Pham: ");
	if (scanf("%d", out_quantity) != 1 || *out_quantity <= 0)
	{
		clearInputBuffer();
		showErrorMessage("[!] So luong khong hop le!");
		return 0;
	}
	clearInputBuffer();
	return 1;
}

// Return value:
// 1  -> valid stock for current quantity
// 0  -> product still has stock but requested quantity is too high
// -1 -> product is out of stock, caller should reselect another product
static int validateAvailableStock(OrderQueue *q, int product_index, int order_quantity)
{
	int reserved_quantity = getReservedQuantityInQueue(q, inventory[product_index].name);
	int available_stock = inventory[product_index].stock_quantity - reserved_quantity;

	if (available_stock <= 0)
	{
		setColor(4);
		printf("\n\t\t\t\t\t\t[!] SAN PHAM DA HET HANG. VUI LONG CHON SAN PHAM KHAC.");
		setColor(7);
		return -1;
	}

	if (available_stock < order_quantity)
	{
		setColor(4);
		printf("\n\t\t\t\t\t\tTU CHOI: SAN PHAM CHI CON %d CHUA DUOC DAT", available_stock);
		printf("\n\t\t\t\t\t\tGOI Y: Vui long giam so luong hoac chon san pham khac.");
		setColor(7);
		return 0;
	}

	return 1;
}

static int readShippingMethod(ShippingMethod *out_shipping_method)
{
	int shipping_choice;
	printf("\n\t\t\t\t\t\tChon phuong thuc van chuyen (1. Hoa toc | 2. Tieu chuan): ");
	if (scanf("%d", &shipping_choice) != 1)
	{
		clearInputBuffer();
		showErrorMessage("[!] Phuong thuc van chuyen khong hop le!");
		return 0;
	}
	clearInputBuffer();

	if (shipping_choice == 1)
	{
		*out_shipping_method = SHIPPING_EXPRESS;
		return 1;
	}
	if (shipping_choice == 2)
	{
		*out_shipping_method = SHIPPING_STANDARD;
		return 1;
	}

	showErrorMessage("[!] Chi duoc chon 1 hoac 2!");
	return 0;
}

// Create and input a new order with stock validation
int insertOrderManual(OrderQueue *q)
{
	Order order;
	CustomerNode *customer_node = NULL;
	int product_index = -1;
	PriorityLevel tier_priority;
	int created_success = 0;

	order.id = generateNextOrderId(q);
	printf("\n\t\t\t\t\t\tMa don duoc tao tu dong: %d", order.id);

	while (1)
	{
		if (!readTrimmedLine("Nhap Ten Khach Hang: ", order.customer_name, sizeof(order.customer_name),
							 "[!] Ten khach hang khong duoc de trong!"))
		{
			continue;
		}

		if (resolveOrderCustomer(order.customer_name, &customer_node, &tier_priority))
		{
			break;
		}
	}

	while (1)
	{
		while (1)
		{
			if (!readTrimmedLine("Nhap Ten San Pham: ", order.product_name, sizeof(order.product_name),
								 "[!] Ten san pham khong duoc de trong!"))
			{
				continue;
			}

			if (resolveOrderProduct(order.product_name, &product_index))
			{
				break;
			}
		}

		int stock_state = 0;
		while (1)
		{
			if (!readOrderQuantity(&order.quantity))
			{
				continue;
			}

			stock_state = validateAvailableStock(q, product_index, order.quantity);
			if (stock_state == 1)
			{
				break;
			}

			if (stock_state == -1)
			{
				break;
			}
		}

		if (stock_state == 1)
		{
			break;
		}

		if (stock_state == -1)
		{
			continue;
		}
	}

	while (!readShippingMethod(&order.shipping_method))
	{
	}

	order.priority = tier_priority;
	if (order.shipping_method == SHIPPING_EXPRESS)
	{
		order.priority = PRIORITY_EXPRESS;
	}

	order.price = inventory[product_index].price;
	strcpy(order.status, "Cho dong goi");

	printf("\n\t\t\t\t\t\tVan chuyen: %s", getShippingMethodText(order.shipping_method));
	printf("\n\t\t\t\t\t\tUu tien don: %s", getPriorityText(order.priority));
	printf("\n\t\t\t\t\t\tTrang thai: %s", order.status);
	printf("\n\t\t\t\t\t\tDon gia ap dung: %lld", order.price);

	{
		std::lock_guard<std::mutex> guard(g_background_order_mutex);
		if (enqueueOrder(q, order))
		{
			saveOrderStateSnapshotLocked(q);
			printf("\n\t\t\t\t\t\t-> THEM DON HANG THANH CONG!!!!\n");
			created_success = 1;
		}
		else
		{
			showErrorMessage("[!] Khong the them don hang vao hang doi!");
		}
	}

	return created_success;
}

static void backgroundProcessOrders(OrderQueue *q)
{
	if (q == NULL)
	{
		g_background_processing_running = false;
		return;
	}

	initBackgroundStations();

	while (1)
	{
		int has_active_station = 0;

		{
			std::lock_guard<std::mutex> guard(g_background_order_mutex);

			for (int i = 0; i < PACKING_STATION_COUNT; i++)
			{
				if (!g_background_stations[i].occupied)
				{
					Order Next_order;
					if (dequeueOrderHeadRuntime(q, &Next_order))
					{
						g_background_stations[i].occupied = 1;
						g_background_stations[i].order = Next_order;
						g_background_stations[i].phase = 1;
						g_background_stations[i].seconds_remaining = 3;
						strcpy(g_background_stations[i].order.status, "Dang xac nhan");
					}
				}
			}

			for (int i = 0; i < PACKING_STATION_COUNT; i++)
			{
				if (g_background_stations[i].occupied)
				{
					has_active_station = 1;
					g_background_stations[i].seconds_remaining--;

					if (g_background_stations[i].seconds_remaining <= 0)
					{
						if (g_background_stations[i].phase == 1)
						{
							g_background_stations[i].phase = 2;
							g_background_stations[i].seconds_remaining = 3;
							strcpy(g_background_stations[i].order.status, "Dang dong goi");
						}
						else if (g_background_stations[i].phase == 2)
						{
							g_background_stations[i].phase = 3;
							g_background_stations[i].seconds_remaining = 3;
							strcpy(g_background_stations[i].order.status, "Dang van chuyen");
						}
						else
						{
							Order completed_order = g_background_stations[i].order;
							strcpy(completed_order.status, "Hoan thanh");
							processCompletedOrder(&completed_order);
							g_background_stations[i].occupied = 0;
							g_background_stations[i].phase = 0;
							g_background_stations[i].seconds_remaining = 0;
						}
					}
				}
			}

			saveOrderStateSnapshotLocked(q);

			if (isOrderQueueEmpty(q) && !has_active_station)
			{
				break;
			}
		}

		sleepPhaseSeconds(1);
	}

	g_background_processing_running = false;
}

void ensureBackgroundOrderProcessing(OrderQueue *q)
{
	if (q == NULL || isOrderQueueEmpty(q) || g_background_processing_running)
	{
		return;
	}

	g_background_processing_running = true;
	std::thread(backgroundProcessOrders, q).detach();
}

int isBackgroundOrderProcessing()
{
	return g_background_processing_running ? 1 : 0;
}

int cancelOrderByIdSafe(OrderQueue *q, int order_id)
{
	if (q == NULL || order_id <= 0)
	{
		return 0;
	}

	std::lock_guard<std::mutex> guard(g_background_order_mutex);
	Order removed_order;
	if (removeOrderById(q, order_id, &removed_order))
	{
		saveOrderStateSnapshotLocked(q);
		return 1;
	}

	for (int i = 0; i < PACKING_STATION_COUNT; i++)
	{
		if (g_background_stations[i].occupied && g_background_stations[i].order.id == order_id)
		{
			g_background_stations[i].occupied = 0;
			g_background_stations[i].phase = 0;
			g_background_stations[i].seconds_remaining = 0;
			saveOrderStateSnapshotLocked(q);
			return 1;
		}
	}

	return 0;
}

// Print single order
void printSingleOrder(Order order)
{
	AmountType total = order.price * order.quantity;
	char ma_don[24];
	sprintf(ma_don, "Order%d", order.id);
	printf("\t| %-12s | %-18s | %-18s | %-8d | %-10s | %-10s | %-18s | %-10lld | %-12lld |\n",
		   ma_don,
		   order.customer_name,
		   order.product_name,
		   order.quantity,
		   getShippingMethodText(order.shipping_method),
		   getPriorityText(order.priority),
		   order.status,
		   order.price,
		   total);
}

void displayOrderProgressFromFile(const char *filename)
{
	std::lock_guard<std::mutex> guard(g_background_order_mutex);

	FILE *fi = fopen(filename, "rt");
	if (fi == NULL)
	{
		setColor(4);
		printf("\n\t\t\t\t\t\t[!] Khong tim thay file du lieu don hang!");
		setColor(7);
		return;
	}

	int total = 0;
	if (fscanf(fi, "%d\n", &total) != 1 || total <= 0)
	{
		fclose(fi);
		setColor(3);
		printf("\n\t\t\t\t\t\tChua co don hang nao de theo doi.");
		setColor(7);
		return;
	}

	int waiting_count = 0;
	int processing_count = 0;
	int done_count = 0;

	printf("\t=============================================================== TIEN DO XU LY DON HANG =========================================================\n");
	printOrderHeader();

	char line[512];
	while (fgets(line, sizeof(line), fi) != NULL)
	{
		Order order;
		int priority = 0;
		int shipping_method = 0;

		int parsed = sscanf(line, "%d,%99[^,],%99[^,],%d,%lld,%d,%d,%99[^\n]",
							&order.id,
							order.customer_name,
							order.product_name,
							&order.quantity,
							&order.price,
							&priority,
							&shipping_method,
							order.status);

		if (parsed != 8)
		{
			continue;
		}

		order.priority = (PriorityLevel)priority;
		order.shipping_method = (ShippingMethod)shipping_method;
		trimString(order.customer_name);
		trimString(order.product_name);
		trimString(order.status);

		if (_stricmp(order.status, "Hoan thanh") == 0 || _stricmp(order.status, "Da giao cho DVVC") == 0)
		{
			done_count++;
		}
		else if (_stricmp(order.status, "Cho dong goi") == 0)
		{
			waiting_count++;
		}
		else
		{
			processing_count++;
		}

		printSingleOrder(order);
	}

	fclose(fi);
	printf("\t================================================================================================================================================\n");
	printf("\n\t\t\t\t\t\tTong don: %d | Cho dong goi: %d | Dang xu ly: %d | Hoan thanh: %d",
		   total,
		   waiting_count,
		   processing_count,
		   done_count);
}
