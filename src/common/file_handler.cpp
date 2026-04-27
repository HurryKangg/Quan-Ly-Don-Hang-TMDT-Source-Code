#include "../../include/order_manager.h"
#include <ctype.h>

// Trim whitespace from string
void trimString(char* str) {
	int i = 0;
	int j = strlen(str) - 1;
	
	// Trim leading spaces
	while (i <= j && isspace(str[i])) {
		i++;
	}
	
	// Trim trailing spaces
	while (j >= i && isspace(str[j])) {
		j--;
	}
	
	// Shift string to beginning
	int k = 0;
	while (i <= j) {
		str[k++] = str[i++];
	}
	str[k] = '\0';
}

// Load a single product record from file
void loadProductRecord(Product inventory[], FILE* fi, int count) {
	int i = 0;
	while (i < count) {
		fscanf(fi, "%d,%[^,],%d,%lld,%d\n",
			&inventory[i].id,
			inventory[i].name,
			&inventory[i].stock_quantity,
			&inventory[i].price,
			&inventory[i].sold_quantity);
		
		// Trim whitespace from product name
		trimString(inventory[i].name);
		i++;
	}
}

// Load entire inventory file
void loadInventoryFile(const char* filename, Product inventory[], int* count) {
	FILE* fi = fopen(filename, "rt");
	if (fi == NULL) {
		printf("\nLoi doc file %s.", filename);
		return;
	}
	fscanf(fi, "%d\n", count);
	loadProductRecord(inventory, fi, *count);
	fclose(fi);
}

// Load a single customer record from file
void loadCustomerRecord(FILE* fi, Customer* customer_ptr) {
	fscanf(fi, "%36[^,],%[^,],%[^,],%d,%[^,],%lld\n",
		customer_ptr->id,
		customer_ptr->name,
		customer_ptr->phone,
		(int*)&customer_ptr->tier,
		customer_ptr->status,
		&customer_ptr->total_spent);
}

static void clearCustomerList(CustomerList* list) {
	if (isCustomerListEmpty(list) == 1) return;
	CustomerNode* node = list->Head;
	while (node != NULL) {
		CustomerNode* Next = node->Next;
		delete node;
		node = Next;
	}
	list->Head = NULL;
	list->Tail = NULL;
}

static void clearOrderQueueNodes(OrderQueue* q) {
	if (isOrderQueueEmpty(q)==1) return;

	OrderNode* node = q->Head;
	while (node != NULL) {
		OrderNode* Next = node->Next;
		delete node;
		node = Next;
	}

	q->Head = NULL;
	q->Tail = NULL;
}

void saveOrderQueueToFile(const char* filename, OrderQueue* q) {
	if (isOrderQueueEmpty(q) == 1) return;

	FILE* fi = fopen(filename, "wt");
	if (fi == NULL) {
		printf("\n\t\t\t\t\t\tKhong the luu file %s", filename);
		return;
	}

	int count = 0;
	for (OrderNode* node = q->Head; node != NULL; node = node->Next) {
		count++;
	}

	fprintf(fi, "%d\n", count);
	for (OrderNode* node = q->Head; node != NULL; node = node->Next) {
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

	fclose(fi);
}

void appendOrderToFile(const char* filename, Order* order) {
	if (order == NULL) return;

	// If the folder/file doesn't exist, create it and write the Header count first.
	FILE* fi = fopen(filename, "rt");
	if (fi == NULL) {
		fi = fopen(filename, "wt");
		if (fi == NULL) {
			printf("\n\t\t\t\t\t\tKhong the tao file %s", filename);
			return;
		}
		fprintf(fi, "0\n");
		fclose(fi);
	}
	else {
		fclose(fi);
	}

	// Reopen in append mode to add the new order record at the end of file.
	fi = fopen(filename, "a+t");
	if (fi == NULL) {
		printf("\n\t\t\t\t\t\tKhong the luu don hang vao file %s", filename);
		return;
	}

	fprintf(fi, "%d,%s,%s,%d,%lld,%d,%d,%s\n",
		order->id,
		order->customer_name,
		order->product_name,
		order->quantity,
		order->price,
		(int)order->priority,
		(int)order->shipping_method,
		order->status);
	fclose(fi);

	// Reopen in read+write mode to update the count at the beginning of the file.
	// fseek to the beginning of the file and overwrite the count — this is the only way
	// to update the Header without rewriting the entire file.
	fi = fopen(filename, "r+t");
	if (fi == NULL) return;

	int count = 0;
	fscanf(fi, "%d\n", &count);
	fseek(fi, 0, SEEK_SET);
	fprintf(fi, "%d\n", count + 1);
	fclose(fi);
}

void loadOrderFile(const char* filename, OrderQueue* q) {
	if (isOrderQueueEmpty(q) == 1) return;

	FILE* fi = fopen(filename, "rt");
	if (fi == NULL) {
		// File doesn't exist, create it with a Header count of 0.
		fi = fopen(filename, "wt");
		if (fi != NULL) {
			fprintf(fi, "0\n");
			fclose(fi);
		}
		return;
	}

	clearOrderQueueNodes(q);

	int count = 0;
	if (fscanf(fi, "%d\n", &count) != 1 || count <= 0) {
		fclose(fi);
		return;
	}

	char line[512];
	while (fgets(line, sizeof(line), fi) != NULL) {
		Order order;
		int priority = 0;
		int shipping_method = 0;

		// Use sscanf with format [^,] to read each field separated by commas.
		// [^\n] at the end to read the entire status string which may contain spaces.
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
			continue; // Skip the line if it has parsing errors or insufficient fields
		}

		order.priority = (PriorityLevel)priority;
		order.shipping_method = (ShippingMethod)shipping_method;
		trimString(order.customer_name);
		trimString(order.product_name);
		trimString(order.status);

		// Only load incomplete orders into the queue.
		// Completed orders don't need further processing, only for historical lookup.
		if (_stricmp(order.status, "Hoan thanh") == 0 || _stricmp(order.status, "Da giao cho DVVC") == 0) {
			continue;
		}
		enqueueOrder(q, order);
	}

	fclose(fi);
}

// Load entire customer file
void loadCustomerFile(const char* filename, CustomerList* list, int* count) {
	FILE* fi = fopen(filename, "rt");
	if (fi == NULL) {
		printf("\n\t\t\t\t\t\tLoi doc file %s.", filename);
		return;
	}

	clearCustomerList(list);
	// Header count can be stale/corrupted; parse all valid records from file instead.
	char Header_line[128];
	if (fgets(Header_line, sizeof(Header_line), fi) == NULL) {
		*count = 0;
		fclose(fi);
		return;
	}

	int loaded_count = 0;
	char line[512];
	while (fgets(line, sizeof(line), fi) != NULL) {
		Customer customer;
		char extra[256];
		extra[0] = '\0';

		int parsed = sscanf(line, "%36[^,],%99[^,],%99[^,],%d,%99[^,],%lld,%255[^\n]",
			customer.id,
			customer.name,
			customer.phone,
			(int*)&customer.tier,
			customer.status,
			&customer.total_spent,
			extra);

		if (parsed < 6) {
			continue;
		}

		// Trim whitespace from customer data
		trimString(customer.id);
		trimString(customer.name);
		trimString(customer.phone);
		trimString(customer.status);

		initOrderQueue(&customer.history);
		if (insertCustomerTail(list, customer)) {
			loaded_count++;
		}
	}

	*count = loaded_count;

	fclose(fi);
}

// Update product count at the beginning of file
void updateProductCountInFile(const char* filename) {
	FILE* fi = fopen(filename, "r+t");
	if (fi == NULL) {
		return;
	}

	// Read current count
	int count = 0;
	fscanf(fi, "%d\n", &count);

	// Seek back to beginning and update count
	fseek(fi, 0, SEEK_SET);
	fprintf(fi, "%d\n", count + 1);

	fclose(fi);
}

// Decrease product count at the beginning of file
void decreaseProductCountInFile(const char* filename) {
	FILE* fi = fopen(filename, "r+t");
	if (fi == NULL) {
		return;
	}

	// Read current count
	int count = 0;
	fscanf(fi, "%d\n", &count);

	// Seek back to beginning and update count
	fseek(fi, 0, SEEK_SET);
	if (count > 0) {
		fprintf(fi, "%d\n", count - 1);
	}

	fclose(fi);
}

// Save entire inventory to file
void saveInventoryToFile(const char* filename, Product inventory[], int count) {
	FILE* fi = fopen(filename, "wt");
	if (fi == NULL) {
		printf("\n\t\t\t\t\t\tKhong the luu file %s", filename);
		return;
	}

	// Write count at the beginning
	fprintf(fi, "%d\n", count);

	// Write all products
	for (int i = 0; i < count; i++) {
		fprintf(fi, "%d,%s,%d,%lld,%d\n",
			inventory[i].id,
			inventory[i].name,
			inventory[i].stock_quantity,
			inventory[i].price,
			inventory[i].sold_quantity);
	}

	fclose(fi);
}

// Append a new product to the end of the file
void appendProductToFile(const char* filename, Product* product) {
	FILE* fi = fopen(filename, "a+t");
	if (fi == NULL) {
		printf("\n\t\t\t\t\t\tKhong the luu thong tin san pham %s", filename);
		return;
	}

	// Write product record
	fprintf(fi, "%d,%s,%d,%lld,%d\n",
		product->id,
		product->name,
		product->stock_quantity,
		product->price,
		product->sold_quantity);

	fclose(fi);

	// Auto update product count
	updateProductCountInFile(filename);
}

// Generate Next product ID by scanning for the actual max ID in the file
void generateNextProductId(int* id) {
	FILE* fi = fopen("data/inventory.txt", "rt");
	if (fi == NULL) {
		*id = 101;
		return;
	}

	int maxId = 100;
	char line[256];
	fgets(line, sizeof(line), fi); // skip count Header
	while (fgets(line, sizeof(line), fi) != NULL) {
		int pid = 0;
		if (sscanf(line, "%d,", &pid) == 1 && pid > maxId)
			maxId = pid;
	}
	fclose(fi);

	*id = maxId + 1;
}



// Append a new customer to the end of the file
void appendCustomerToFile(const char* filename, Customer* customer) {
	FILE* fi = fopen(filename, "a+t");
	if (fi == NULL) {
		printf("\n\t\t\t\t\t\tKhong the luu thong tin khach hang %s", filename);
		return;
	}

	// Write customer record
	fprintf(fi, "%s,%s,%s,%d,%s,%lld\n",
		customer->id,
		customer->name,
		customer->phone,
		customer->tier,
		customer->status,
		customer->total_spent);

	fclose(fi);

	// Auto update customer count
	updateCustomerCountInFile(filename);
}

void updateCustomerCountInFile(const char* filename) {
	FILE* fi = fopen(filename, "r+t");
	if (fi == NULL) {
		return;
	}

	// Count valid customer records by parsing the file instead of relying on the Header count,
	// which can become inaccurate due to crashes or manual edits. This way the function can
	// This will always ensure the count at the beginning of the file is correct even if records were added/removed outside of normal operations.
	int count = 0;
	char line[512];
	if (fgets(line, sizeof(line), fi) != NULL) { // Bỏ qua dòng Header cũ
		while (fgets(line, sizeof(line), fi) != NULL) {
			char id[37], name[100], phone[100], status[100], extra[256];
			int tier;
			long long total;
			extra[0] = '\0';

			int parsed = sscanf(line, "%36[^,],%99[^,],%99[^,],%d,%99[^,],%lld,%255[^\n]",
				id, name, phone, &tier, status, &total, extra);
			if (parsed >= 6) {
				count++;
			}
		}
	}

	// Seek back to beginning and update count
	fseek(fi, 0, SEEK_SET);
	fprintf(fi, "%d\n", count);

	fclose(fi);
}

// Decrease customer count at the beginning of file
void decreaseCustomerCountInFile(const char* filename) {
	FILE* fi = fopen(filename, "r+t");
	if (fi == NULL) {
		return;
	}

	int count = 0;
	char line[512];
	if (fgets(line, sizeof(line), fi) != NULL) {
		while (fgets(line, sizeof(line), fi) != NULL) {
			char id[37], name[100], phone[100], status[100], extra[256];
			int tier;
			long long total;
			extra[0] = '\0';

			int parsed = sscanf(line, "%36[^,],%99[^,],%99[^,],%d,%99[^,],%lld,%255[^\n]",
				id, name, phone, &tier, status, &total, extra);
			if (parsed >= 6) {
				count++;
			}
		}
	}

	fseek(fi, 0, SEEK_SET);
	fprintf(fi, "%d\n", count);

	fclose(fi);
}

// Save entire customer list to file
void saveCustomerFile(const char* filename, CustomerList* list, int count) {
	FILE* fi = fopen(filename, "w+t");
	if (fi == NULL) {
		printf("\n\t\t\t\t\t\tLoi ghi file %s.", filename);
		return;
	}

	// Write count first
	fprintf(fi, "%d\n", count);

	// Write all customer records
	CustomerNode* node = list->Head;
	while (node != NULL) {
		fprintf(fi, "%s,%s,%s,%d,%s,%lld\n",
			node->Info.id,
			node->Info.name,
			node->Info.phone,
			node->Info.tier,
			node->Info.status,
			node->Info.total_spent);
		node = node->Next;
	}

	fclose(fi);
}
