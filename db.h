#pragma once
#include <string>
#include <vector>

bool db_init(const std::string& dbPath, std::string& err);
bool db_exec(const char* sql, std::string& err);
bool db_prepare_schema(std::string& err);

bool db_insert_asset(const std::string& code, const std::string& name, const std::string& category, int location, std::string& err);

bool db_ensure_location(const std::string& name, int& outId, std::string& err);

bool db_next_code_for_year(int year, std::string& outCode, std::string& err);

bool db_find_asset_id_by_code(const std::string& code, int& outId, std::string& err);
bool db_ensure_employee(const std::string& name, int& outId, std::string& err);
bool db_add_movement(int assetId, const std::string& action, int employeeId, int locationId, const std::string& note, std::string& err);

struct AssetRow {
	std::string code, name, category, location, created_at;
	int is_active{};
	std::string last_action;
	std::string last_emp;
	std::string last_loc;
	std::string last_ts;
};
bool db_list_assets(const std::string& q, std::vector<AssetRow>& out, std::string& err);
bool db_delete_asset(const std::string& code, std::string& err);
bool db_asset_exists(const std::string& code, bool& exists, std::string& err);

