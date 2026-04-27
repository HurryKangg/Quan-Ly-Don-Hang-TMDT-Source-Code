#include "../../include/order_manager.h"
#include <vector>

static OrderQueue completed_history_queue;
static int completed_history_initialized = 0;

static int isDoneOrderStatus(const char* status) {
	if (status == NULL) return 0;
	return (_stricmp(status, "Hoan thanh") == 0 || _stricmp(status, "Da giao cho DVVC") == 0) ? 1 : 0;
}

static int queueContainsOrderId(const OrderQueue* q, int id) {
	if (q == NULL) return 0;
	for (OrderNode* node = q->Head; node != NULL; node = node->Next) {
		if (node->Info.id == id) {
			return 1;
		}
	}
	return 0;
}

static int vectorContainsOrderId(const std::vector<Order>& orders, int id) {
	for (size_t i = 0; i < orders.size(); i++) {
		if (orders[i].id == id) {
			return 1;
		}
	}
	return 0;
}

static void ensureCompletedHistoryInitialized() {
	if (completed_history_initialized == 0) {
		initOrderQueue(&completed_history_queue);
		completed_history_initialized = 1;
	}
}

static void clearOrderNodes(OrderQueue* q) {
	if (q == NULL) return;

	OrderNode* node = q->Head;
	while (node != NULL) {
		OrderNode* Next = node->Next;
		delete node;
		node = Next;
	}

	q->Head = NULL;
	q->Tail = NULL;
}

static void appendOrderTail(OrderQueue* q, const Order* order) {
	if (q == NULL || order == NULL) return;

	OrderNode* node = createOrderNode(*order);
	if (node == NULL) return;

	if (q->Head == NULL) {
		q->Head = q->Tail = node;
		return;
	}

	q->Tail->Next = node;
	q->Tail = node;
}

void resetCompletedOrderHistory() {
	ensureCompletedHistoryInitialized();
	clearOrderNodes(&completed_history_queue);
}

static void updateCustomerRevenue(const Order* order) {
	if (order == NULL) return;

	CustomerNode* customer_node = findCustomerByName(&customer_list, order->customer_name);
	if (customer_node == NULL) return;

	long long order_revenue = order->price * (long long)order->quantity;
	customer_node->Info.total_spent += order_revenue;
	autoUpgradeCustomerTier(&customer_list, 0);
}

int getOrderPriorityRank(const Order* order) {
	if (order == NULL) return 3;

	// Why this helper exists:
	// We compare priorities in many places (queue sorting, preemption, logging).
	// A single normalization point prevents duplicated if/else chains and keeps
	// all modules aligned on the same business rule: 1 (highest) -> 3 (lowest).
	int raw = (int)order->priority;
	if (raw < 1 || raw > 3) return PRIORITY_NORMAL;
	return raw;
}

static int compareOrderPriority(const Order* lhs, const Order* rhs) {
	// Returning positive means lhs should be placed aHead of rhs in the queue.
	int lhs_rank = getOrderPriorityRank(lhs);
	int rhs_rank = getOrderPriorityRank(rhs);
	if (lhs_rank != rhs_rank) {
		return lhs_rank < rhs_rank ? 1 : -1;
	}

	return 0;
}

static void appendRevenueLog(const Order* order) {
	if (order == NULL) return;

	FILE* fi = fopen("data/order_revenue_log.txt", "a+t");
	if (fi == NULL) {
		return;
	}

	time_t now = time(NULL);
	struct tm local_tm;
	localtime_s(&local_tm, &now);

	char day[11];
	strftime(day, sizeof(day), "%Y-%m-%d", &local_tm);
	long long revenue = order->price * (long long)order->quantity;

	fprintf(fi, "%s,%d,%lld\n", day, order->id, revenue);
	fclose(fi);
}

void processCompletedOrder(const Order* order) {
	if (order == NULL) return;
	ensureCompletedHistoryInitialized();

	for (int i = 0; i < product_count; i++) {
		if (_stricmp(inventory[i].name, order->product_name) == 0) {
			int deducted_quantity = order->quantity;
			if (deducted_quantity > inventory[i].stock_quantity) {
				printf("\n\t\t\t\t\t\t[CANH BAO] Don %d vuot ton kho %s (ton=%d, don=%d).",
					order->id,
					inventory[i].name,
					inventory[i].stock_quantity,
					order->quantity);
				deducted_quantity = inventory[i].stock_quantity;
			}

			inventory[i].stock_quantity -= deducted_quantity;
			inventory[i].sold_quantity += deducted_quantity;
			break;
		}
	}

	saveInventoryToFile("data/inventory.txt", inventory, product_count);
	updateCustomerRevenue(order);
	appendRevenueLog(order);

	Order completed_order = *order;
	strcpy(completed_order.status, "Hoan thanh");

	CustomerNode* customer_node = findCustomerByName(&customer_list, order->customer_name);
	if (customer_node != NULL) {
		appendOrderTail(&customer_node->Info.history, &completed_order);
	}

	appendOrderTail(&completed_history_queue, &completed_order);
}

void saveOrderQueueWithHistory(const char* filename, OrderQueue* pending_queue) {
	if (filename == NULL || pending_queue == NULL) return;
	ensureCompletedHistoryInitialized();

	std::vector<Order> persisted_completed_orders;
	FILE* read_ptr = fopen(filename, "rt");
	if (read_ptr != NULL) {
		char line[512];
		if (fgets(line, sizeof(line), read_ptr) != NULL) {
			while (fgets(line, sizeof(line), read_ptr) != NULL) {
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

				if (parsed != 8) {
					continue;
				}

				order.priority = (PriorityLevel)priority;
				order.shipping_method = (ShippingMethod)shipping_method;
				trimString(order.customer_name);
				trimString(order.product_name);
				trimString(order.status);

				if (!isDoneOrderStatus(order.status)) {
					continue;
				}

				if (queueContainsOrderId(pending_queue, order.id)) {
					continue;
				}

				if (queueContainsOrderId(&completed_history_queue, order.id)) {
					continue;
				}

				if (vectorContainsOrderId(persisted_completed_orders, order.id)) {
					continue;
				}

				persisted_completed_orders.push_back(order);
			}
		}
		fclose(read_ptr);
	}

	FILE* fi = fopen(filename, "wt");
	if (fi == NULL) {
		printf("\n\t\t\t\t\t\tKhong the luu file %s", filename);
		return;
	}

	size_t total_count = 0;
	for (OrderNode* node = pending_queue->Head; node != NULL; node = node->Next) total_count++;
	for (OrderNode* node = completed_history_queue.Head; node != NULL; node = node->Next) total_count++;
	total_count += persisted_completed_orders.size();

	fprintf(fi, "%zu\n", total_count);

	for (OrderNode* node = pending_queue->Head; node != NULL; node = node->Next) {
		Order* order = &node->Info;
		fprintf(fi, "%d,%s,%s,%d,%lld,%d,%d,%s\n",
			order->id,
			order->customer_name,
			order->product_name,
			order->quantity,
			order->price,
			(int)order->priority,
			(int)order->shipping_method,
			order->status);
	}

	for (OrderNode* node = completed_history_queue.Head; node != NULL; node = node->Next) {
		Order* order = &node->Info;
		fprintf(fi, "%d,%s,%s,%d,%lld,%d,%d,%s\n",
			order->id,
			order->customer_name,
			order->product_name,
			order->quantity,
			order->price,
			(int)order->priority,
			(int)order->shipping_method,
			order->status);
	}

	for (size_t i = 0; i < persisted_completed_orders.size(); i++) {
		Order* order = &persisted_completed_orders[i];
		fprintf(fi, "%d,%s,%s,%d,%lld,%d,%d,%s\n",
			order->id,
			order->customer_name,
			order->product_name,
			order->quantity,
			order->price,
			(int)order->priority,
			(int)order->shipping_method,
			order->status);
	}

	fclose(fi);
}

OrderNode* createOrderNode(Order x) {
	OrderNode* p = new OrderNode();
	if (p == NULL) return NULL;
	p->Info = x;
	p->Next = NULL;
	return p;
}

int isOrderQueueEmpty(OrderQueue* q) {
	return q->Head == NULL ? 1 : 0;
}

void initOrderQueue(OrderQueue* q) {
    q->Head = NULL;
    q->Tail = NULL;
}

// Core Operations - Order Queue
int enqueueOrder(OrderQueue* q, Order order) {
	OrderNode* p = createOrderNode(order);
	if (p == NULL) return 0;

	if (isOrderQueueEmpty(q) == 1) {
		q->Head = q->Tail = p;
		return 1;
	}

	// Why linked-list insertion is done here instead of sorting later:
	// keeping queue always sorted makes dequeue O(1) for highest-priority order,
	// which is critical because dispatch/preemption reads queue Head every tick.
	// Ordering rule: lower rank means higher priority (1 > 2 > 3), stable on ties.
	if (compareOrderPriority(&order, &q->Head->Info) > 0) {
		p->Next = q->Head;
		q->Head = p;
		return 1;
	}

	OrderNode* prev = q->Head;
	OrderNode* cur = q->Head->Next;
	while (cur != NULL && compareOrderPriority(&cur->Info, &order) >= 0) {
		prev = cur;
		cur = cur->Next;
	}

	prev->Next = p;
	p->Next = cur;
	if (cur == NULL) {
		q->Tail = p;
	}
	return 1;

}

// Dequeue - Process Order
int dequeueOrder(OrderQueue* q, Order* out_order) {
	if (isOrderQueueEmpty(q) == 1) {
		printf("\n\t\t\t\t\t\tDANH SACH DON HANG RONG !!!");
		return 0;
	}

	OrderNode* temp = q->Head;
	Order processed_order = temp->Info;
	strcpy(processed_order.status, "Da giao cho DVVC");
	long long order_revenue = processed_order.price * (long long)processed_order.quantity;

	if (out_order != NULL) {
		*out_order = processed_order;
	}
	printf("\n\t\t\t\t\t\tXU LY DON HANG: %d - %s", processed_order.id, processed_order.customer_name);
	printf("\n\t\t\t\t\t\tTrang thai: %s", processed_order.status);
	printf("\n\t\t\t\t\t\tDoanh thu ghi nhan: %lld", order_revenue);

	processCompletedOrder(&processed_order);
	q->Head = q->Head->Next;
	if (q->Head == NULL) q->Tail = NULL;
	delete(temp);
	saveOrderQueueToFile("data/orders.txt", q);
	return 1;
}

