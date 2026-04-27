#include "../../include/order_manager.h"

void initCustomerList(CustomerList* l) {
	if (l == NULL) return;
	l->Head = NULL;
	l->Tail = NULL;
}

CustomerNode* createCustomerNode(Customer customer) {
	CustomerNode* p = new CustomerNode();
	if (p == NULL) return NULL;
	p->Info = customer;
	p->Next = NULL;
	return p;
}
// Check if customer list is empty
int isCustomerListEmpty(CustomerList* l) {
	return l->Head == NULL ? 1 : 0;
}

// Insert a customer at the end of linked list
int insertCustomerTail(CustomerList* l, Customer customer) {
	CustomerNode* node = createCustomerNode(customer);
	if (node == NULL) return 0;
	if (isCustomerListEmpty(l) == 1) {
		l->Head = l->Tail = node;
	}
	else {
		l->Tail->Next = node;
		l->Tail = node;
	}
	return 1;
}
