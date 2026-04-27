#include "../../include/order_manager.h"

// Inventory table header
void printProductHeader() {
	printf("\t\t\t\t| %-16s | %-25s | %-12s | %-10s | %8s |\n",
		"MaSP", "TenSP", "SoLuong", "DonGia", "DaBan");
	printf("\t\t\t\t|------------------|---------------------------|--------------|------------|----------|\n");
}

// Order table header
void printOrderHeader() {
	printf("\t| %-12s | %-18s | %-18s | %-8s | %-10s | %-10s | %-18s | %-10s | %-12s |\n",
		"Ma Don Hang", "Ten Khach Hang", "Ten San Pham", "So Luong", "Van Chuyen", "Uu Tien", "Trang Thai", "Don Gia", "Tong Tien");
    printf("\t|--------------|--------------------|--------------------|----------|------------|------------|--------------------|------------|--------------|\n");
}
// Customer table header
void printCustomerHeader() {
	printf("\t\t\t| %-12s | %-20s | %-12s | %-8s | %-12s | %12s |\n",
		"MaKH", "TenKH", "DienThoai", "Hang", "TrangThai", "TongTien");
	printf("\t\t\t|--------------|----------------------|--------------|----------|--------------|--------------|\n");
}
