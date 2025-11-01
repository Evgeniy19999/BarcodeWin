#include "db.h"
#include "sqlite3.h"


static sqlite3* g_db = nullptr;

bool db_exec(const char* sql, std::string& err) {
	char* errmsg = nullptr;
	int rc = sqlite3_exec(g_db, sql, nullptr, nullptr, &errmsg);
	if (rc != SQLITE_OK) {
		if (errmsg) { err = errmsg; sqlite3_free(errmsg); }
		else err = "sqlite3_exec failed";
		return false;
	}
	return true;
}

bool db_init(const std::string& dbPath, std::string& err) {
	if (sqlite3_open(dbPath.c_str(), &g_db) != SQLITE_OK) {
		err = sqlite3_errmsg(g_db);
		return false;
	}
	std::string e;
	if (!db_exec("PRAGMA foreign_keys = ON;", e)) return false;
	if (!db_exec("PRAGMA journal_mode = WAL;", e)) return false;
	return true;

}

bool db_prepare_schema(std::string& err) {
	const char* schema = "CREATE TABLE IF NOT EXISTS locations ("
		"	id INTEGER PRIMARY KEY AUTOINCREMENT,"
		"	name TEXT NOT NULL UNIQUE"
		");"
		"CREATE TABLE IF NOT EXISTS employees ("
		"	id INTEGER PRIMARY KEY AUTOINCREMENT,"
		"	name TEXT NOT NULL"
		");"
		"CREATE TABLE IF NOT EXISTS assets ("
		"	id INTEGER PRIMARY KEY AUTOINCREMENT,"
		"	code TEXT NOT NULL UNIQUE,"
		"	name TEXT NOT NULL,"
		"	category TEXT,"
		"	location_id INTEGER REFERENCES locations(id) ON UPDATE CASCADE ON DELETE SET NULL,"
		"	created_at TEXT NOT NULL DEFAULT (datetime('now')),"
		"	is_active INTEGER NOT NULL DEFAULT 1"
		");"
		"CREATE TABLE IF NOT EXISTS movements ("
		"	id INTEGER PRIMARY KEY AUTOINCREMENT,"
		"	asset_id INTEGER NOT NULL REFERENCES assets(id) ON DELETE CASCADE,"
		"	action TEXT NOT NULL,"
		"	employee_id INTEGER REFERENCES employees(id),"
		"	location_id INTEGER REFERENCES locations(id),"
		"	ts TEXT NOT NULL DEFAULT (datetime('now')),"
		"	note TEXT"
		");";
	return db_exec(schema, err);

}

bool db_insert_asset(const std::string& code, const std::string& name, const std::string& category, int locationId, std::string& err) {
	const char* sql = "INSERT INTO assets (code,name,category,location_id) VALUES(?,?,?,?);";
	sqlite3_stmt* st = nullptr;
	if (sqlite3_prepare_v2(g_db, sql, -1, &st, nullptr) != SQLITE_OK) {
		err = sqlite3_errmsg(g_db);
		return false;
	}
	sqlite3_bind_text(st, 1, code.c_str(), -1, SQLITE_TRANSIENT);
	sqlite3_bind_text(st, 2, name.c_str(), -1, SQLITE_TRANSIENT);
	sqlite3_bind_text(st, 3, category.c_str(), -1, SQLITE_TRANSIENT);
	if (locationId > 0) sqlite3_bind_int(st, 4, locationId); else sqlite3_bind_null(st, 4);

	int rc = sqlite3_step(st);
	sqlite3_finalize(st);
	if (rc != SQLITE_DONE) {
		err = sqlite3_errmsg(g_db);
		return false;
	}
	return true;
}

#include <cstdio>
#include <string>

extern "C" {
#include "sqlite3.h"
}

static int get_int_from_stmt(sqlite3_stmt* st, int col) {
	return sqlite3_column_type(st, col) == SQLITE_NULL ? 0 : sqlite3_column_int(st, col);
}

bool db_ensure_location(const std::string& name, int& outId, std::string& err) {
	outId = 0;

	const char* q1 = "SELECT id FROM locations WHERE name=?;";
	sqlite3_stmt* st = nullptr;
	if (sqlite3_prepare_v2(g_db, q1, -1, &st, nullptr) != SQLITE_OK) { err = sqlite3_errmsg(g_db); return false; }
	sqlite3_bind_text(st, 1, name.c_str(), -1, SQLITE_TRANSIENT);
	int rc = sqlite3_step(st);
	if (rc == SQLITE_ROW) {
		outId = get_int_from_stmt(st, 0);
		sqlite3_finalize(st);
		return true;
	}
	sqlite3_finalize(st);

	const char* q2 = "INSERT INTO locations(name) VALUES(?);";
	if (sqlite3_prepare_v2(g_db, q2, -1, &st, nullptr) != SQLITE_OK) { err = sqlite3_errmsg(g_db); return false; }
	sqlite3_bind_text(st, 1, name.c_str(), -1, SQLITE_TRANSIENT);
	rc = sqlite3_step(st);
	sqlite3_finalize(st);
	if (rc != SQLITE_DONE) { err = sqlite3_errmsg(g_db); return false; }

	outId = (int)sqlite3_last_insert_rowid(g_db);
	return true;
}

bool db_next_code_for_year(int year, std::string& outCode, std::string& err) {
	char likePattern[32];
	std::snprintf(likePattern, sizeof(likePattern), "AST-%04d-%%%%", year);

	const char* q = "SELECT code FROM assets WHERE code LIKE ? ORDER BY code DESC LIMIT 1;";
	sqlite3_stmt* st = nullptr;
	if (sqlite3_prepare_v2(g_db, q, -1, &st, nullptr) != SQLITE_OK) { err = sqlite3_errmsg(g_db); return false; }
	sqlite3_bind_text(st, 1, likePattern, -1, SQLITE_TRANSIENT);

	int rc = sqlite3_step(st);
	int next = 1;
	if (rc == SQLITE_ROW) {
		const unsigned char* txt = sqlite3_column_text(st, 0);
		if (txt) {
			std::string last = (const char*)txt;
			if (last.size() >= 15) {
				int n = std::atoi(last.substr(last.size() - 6).c_str());
				next = n + 1;
			}
		}
	}
	sqlite3_finalize(st);

	char buf[32];
	std::snprintf(buf, sizeof(buf), "AST-%04d-%06d", year, next);
	outCode = buf;
	return true;
}

bool db_find_asset_id_by_code(const std::string& code, int& outId, std::string& err) {
	outId = 0;
	const char* q = "SELECT id FROM assets WHERE code=?;";
	sqlite3_stmt* st = nullptr;
	if (sqlite3_prepare_v2(g_db, q, -1, &st, nullptr) != SQLITE_OK) { err = sqlite3_errmsg(g_db); return false; }
	sqlite3_bind_text(st, 1, code.c_str(), -1, SQLITE_TRANSIENT);
	int rc = sqlite3_step(st);
	if (rc == SQLITE_ROW) outId = sqlite3_column_int(st, 0);
	sqlite3_finalize(st);
	return rc == SQLITE_ROW;
}

bool db_ensure_employee(const std::string& name, int& outId, std::string& err) {
	outId = 0;
	const char* q1 = "SELECT id FROM employees WHERE name=?;";
	sqlite3_stmt* st = nullptr;
	if (sqlite3_prepare_v2(g_db, q1, -1, &st, nullptr) != SQLITE_OK) { err = sqlite3_errmsg(g_db); return false; }
	sqlite3_bind_text(st, 1, name.c_str(), -1, SQLITE_TRANSIENT);
	int rc = sqlite3_step(st);
	if (rc == SQLITE_ROW) {
		outId = sqlite3_column_int(st, 0);
		sqlite3_finalize(st);
		return true;
	}
	sqlite3_finalize(st);
	const char* q2 = "INSERT INTO employees(name) VALUES(?);";
	if (sqlite3_prepare_v2(g_db, q2, -1, &st, nullptr) != SQLITE_OK) { err = sqlite3_errmsg(g_db); return false; }
	sqlite3_bind_text(st, 1, name.c_str(), -1, SQLITE_TRANSIENT);
	rc = sqlite3_step(st);
	sqlite3_finalize(st);
	if (rc != SQLITE_DONE) { err = sqlite3_errmsg(g_db); return false; }
	outId = (int)sqlite3_last_insert_rowid(g_db);
	return true;
}

bool db_add_movement(int assetId, const std::string& action, int employeeId, int locationId,
	const std::string& note, std::string& err) {
	const char* q = "INSERT INTO movements(asset_id, action, employee_id, location_id, note) "
		"VALUES(?, ?, ?, ?, ?);";
	sqlite3_stmt* st = nullptr;
	if (sqlite3_prepare_v2(g_db, q, -1, &st, nullptr) != SQLITE_OK) { err = sqlite3_errmsg(g_db); return false; }
	sqlite3_bind_int(st, 1, assetId);
	sqlite3_bind_text(st, 2, action.c_str(), -1, SQLITE_TRANSIENT);
	if (employeeId > 0) sqlite3_bind_int(st, 3, employeeId); else sqlite3_bind_null(st, 3);
	if (locationId > 0) sqlite3_bind_int(st, 4, locationId); else sqlite3_bind_null(st, 4);
	if (!note.empty()) sqlite3_bind_text(st, 5, note.c_str(), -1, SQLITE_TRANSIENT);
	else sqlite3_bind_null(st, 5);
	int rc = sqlite3_step(st);
	sqlite3_finalize(st);
	if (rc != SQLITE_DONE) { err = sqlite3_errmsg(g_db); return false; }
	return true;
}

bool db_list_assets(const std::string& q,
	std::vector<AssetRow>& out,
	std::string& err)
{
	out.clear();
	const char* sql =
		"SELECT "
		" a.code, a.name, a.category, IFNULL(l0.name,''), a.created_at, a.is_active, "

		
		" IFNULL((SELECT m.action FROM movements m "
		" WHERE m.asset_id=a.id "
		" ORDER BY m.ts DESC, m.id DESC LIMIT 1),'') AS last_action, "

		
		" IFNULL((SELECT e.name FROM movements m "
		" LEFT JOIN employees e ON e.id=m.employee_id "
		" WHERE m.asset_id=a.id "
		" ORDER BY m.ts DESC, m.id DESC LIMIT 1),'') AS last_emp, "

		
		" IFNULL((SELECT l.name FROM movements m "
		" LEFT JOIN locations l ON l.id=m.location_id "
		" WHERE m.asset_id=a.id "
		" ORDER BY m.ts DESC, m.id DESC LIMIT 1),'') AS last_loc, "

		
		" IFNULL((SELECT m.ts FROM movements m "
		" WHERE m.asset_id=a.id "
		" ORDER BY m.ts DESC, m.id DESC LIMIT 1),'') AS last_ts "

		"FROM assets a "
		"LEFT JOIN locations l0 ON l0.id = a.location_id "
		"WHERE (?='' OR a.code LIKE ? OR a.name LIKE ?) "
		"ORDER BY a.created_at DESC;";

	sqlite3_stmt* st = nullptr;
	if (sqlite3_prepare_v2(g_db, sql, -1, &st, nullptr) != SQLITE_OK) {
		err = sqlite3_errmsg(g_db);
		return false;
	}

	std::string like = "%" + q + "%";
	sqlite3_bind_text(st, 1, q.c_str(), -1, SQLITE_TRANSIENT);
	sqlite3_bind_text(st, 2, like.c_str(), -1, SQLITE_TRANSIENT);
	sqlite3_bind_text(st, 3, like.c_str(), -1, SQLITE_TRANSIENT);

	while (sqlite3_step(st) == SQLITE_ROW) {
		AssetRow r;
		r.code = (const char*)sqlite3_column_text(st, 0);
		r.name = (const char*)sqlite3_column_text(st, 1);
		r.category = (const char*)sqlite3_column_text(st, 2);
		r.location = (const char*)sqlite3_column_text(st, 3);
		r.created_at = (const char*)sqlite3_column_text(st, 4);
		r.is_active = sqlite3_column_int(st, 5);
		r.last_action = (const char*)sqlite3_column_text(st, 6);
		r.last_emp = (const char*)sqlite3_column_text(st, 7);
		r.last_loc = (const char*)sqlite3_column_text(st, 8);
		r.last_ts = (const char*)sqlite3_column_text(st, 9);
		out.push_back(std::move(r));
	}
	sqlite3_finalize(st);
	return true;
}

bool db_delete_asset(const std::string& code, std::string& err) {
	const char* sql = "DELETE FROM assets WHERE code = ?;";
	sqlite3_stmt* st = nullptr;

	if (sqlite3_prepare_v2(g_db, sql, -1, &st, nullptr) != SQLITE_OK) {
		err = sqlite3_errmsg(g_db);
		return false;
		}

	sqlite3_bind_text(st, 1, code.c_str(), -1, SQLITE_TRANSIENT);

	bool ok = (sqlite3_step(st) == SQLITE_DONE);
	if (!ok) err = sqlite3_errmsg(g_db);

	sqlite3_finalize(st);
	return ok;
}

bool db_asset_exists(const std::string& code, bool& exists, std::string& err)
{
	exists = false;
	const char* sql = "SELECT 1 FROM assets WHERE code = ? LIMIT 1;";
	sqlite3_stmt* st = nullptr;

	if (sqlite3_prepare_v2(g_db, sql, -1, &st, nullptr) != SQLITE_OK) {
		err = sqlite3_errmsg(g_db);
		return false;
	}
	sqlite3_bind_text(st, 1, code.c_str(), -1, SQLITE_TRANSIENT);

	int rc = sqlite3_step(st);
	if (rc == SQLITE_ROW) exists = true;         // нашли точное совпадение
	else if (rc == SQLITE_DONE) exists = false;  // нет строк
	else { err = sqlite3_errmsg(g_db); sqlite3_finalize(st); return false; }

	sqlite3_finalize(st);
	return true;
}

