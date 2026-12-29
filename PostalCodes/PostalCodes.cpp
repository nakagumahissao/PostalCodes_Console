#include <algorithm>
#include <cctype>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <sqlite3.h>
#include <string>
#include <string_view>

#if defined(_WIN32)
    #include <windows.h>
#else
    #include <limits.h>
    #include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

    struct SqliteDbDeleter {
        void operator()(sqlite3* db) const noexcept {
            if (db) {
                sqlite3_close(db);
            }
        }
    };

    struct SqliteStmtDeleter {
        void operator()(sqlite3_stmt* stmt) const noexcept {
            if (stmt) {
                sqlite3_finalize(stmt);
            }
        }
    };

    using UniqueDb = std::unique_ptr<sqlite3, SqliteDbDeleter>;
    using UniqueStmt = std::unique_ptr<sqlite3_stmt, SqliteStmtDeleter>;

#if defined(_WIN32)
    class ConsoleCodePageGuard {
    public:
        ConsoleCodePageGuard(UINT in_cp, UINT out_cp)
            : prev_in_(GetConsoleCP()), prev_out_(GetConsoleOutputCP()) {
            SetConsoleCP(in_cp);
            SetConsoleOutputCP(out_cp);
        }

        ~ConsoleCodePageGuard() {
            SetConsoleCP(prev_in_);
            SetConsoleOutputCP(prev_out_);
        }

        ConsoleCodePageGuard(const ConsoleCodePageGuard&) = delete;
        ConsoleCodePageGuard& operator=(const ConsoleCodePageGuard&) = delete;

    private:
        UINT prev_in_;
        UINT prev_out_;
    };
#else
    class ConsoleCodePageGuard {
    public:
        ConsoleCodePageGuard(unsigned int, unsigned int) noexcept {}
    };
#endif

    [[nodiscard]] constexpr bool is_valid_postal_input(std::string_view input) noexcept {
        if (input.size() != 8 || input[3] != '-') {
            return false;
        }
        for (std::size_t i = 0; i < input.size(); ++i) {
            if (i == 3) {
                continue;
            }
            const auto ch = static_cast<unsigned char>(input[i]);
            if (ch < '0' || ch > '9') {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] std::string normalize_postal_code(std::string_view ddd_dddd) {
        std::string normalized;
        normalized.reserve(7);
        normalized.append(ddd_dddd.substr(0, 3));
        normalized.append(ddd_dddd.substr(4, 4));
        return normalized;
    }

    [[nodiscard]] std::string_view trim_ascii_whitespace(std::string_view sv) noexcept {
        constexpr std::string_view kWs = " \t\r\n";
        const auto start = sv.find_first_not_of(kWs);
        if (start == std::string_view::npos) {
            return {};
        }
        const auto end = sv.find_last_not_of(kWs);
        return sv.substr(start, end - start + 1);
    }

    [[nodiscard]] fs::path exe_directory() {
#if defined(_WIN32)
        wchar_t buffer[MAX_PATH]{};
        const DWORD len = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
        if (len == 0 || len == MAX_PATH) {
            return fs::current_path();
        }
        return fs::path(buffer).parent_path();
#else
        char buffer[PATH_MAX]{};
        const ssize_t len = ::readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
        if (len <= 0) {
            return fs::current_path();
        }
        buffer[len] = '\0';
        return fs::path(buffer).parent_path();
#endif
    }

    [[nodiscard]] fs::path resolve_db_path(int argc, char* argv[]) {
        if (argc > 1) {
            return fs::path(argv[1]);
        }
        const fs::path beside_exe = exe_directory() / "PostalCodes.db";
        if (fs::exists(beside_exe)) {
            return beside_exe;
        }
        return fs::path("PostalCodes.db");
    }

    void lookup_postal_code(sqlite3* db, std::string_view yuubin_bango) {
        static constexpr const char* kSql =
            "SELECT COALESCE(ProvinceKanji, '') || "
            "       COALESCE(ShiMachiGunMuraKanji, '') || "
            "       COALESCE(AddressKanji, '') "
            "FROM PostalCodes "
            "WHERE YuubinBango = ?1;";

        sqlite3_stmt* raw_stmt = nullptr;
        if (sqlite3_prepare_v2(db, kSql, -1, &raw_stmt, nullptr) != SQLITE_OK) {
            std::cerr << "Query prepare failed: " << sqlite3_errmsg(db) << '\n';
            return;
        }
        UniqueStmt stmt(raw_stmt);

        const int bytes = static_cast<int>(yuubin_bango.size());
        sqlite3_bind_text(stmt.get(), 1, yuubin_bango.data(), bytes, SQLITE_TRANSIENT);

        int rows_found = 0;
        int rc = SQLITE_OK;
        while ((rc = sqlite3_step(stmt.get())) == SQLITE_ROW) {
            const unsigned char* text = sqlite3_column_text(stmt.get(), 0);
            if (text) {
                std::string_view address(reinterpret_cast<const char*>(text));
                std::cout << address << '\n';
            } else {
                std::cout << '\n';
            }
            ++rows_found;
        }

        if (rc != SQLITE_DONE) {
            std::cerr << "Query execution failed: " << sqlite3_errmsg(db) << '\n';
        } else if (rows_found == 0) {
            std::cout << std::format("No address found for {}\n", yuubin_bango);
        }
    }

} // namespace

int main(int argc, char* argv[]) {
#if defined(_WIN32)
    const ConsoleCodePageGuard cp_guard(CP_UTF8, CP_UTF8);
#else
    const ConsoleCodePageGuard cp_guard(0, 0);
#endif

    const fs::path db_path = resolve_db_path(argc, argv);
    const std::string db_path_utf8 = db_path.string();

    sqlite3* raw_db = nullptr;
    if (sqlite3_open_v2(db_path_utf8.c_str(), &raw_db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
        std::cerr << "Failed to open database '" << db_path_utf8 << "': "
                  << (raw_db ? sqlite3_errmsg(raw_db) : "out of memory") << '\n';
        if (raw_db) {
            sqlite3_close(raw_db);
        }
        return 1;
    }
    UniqueDb db(raw_db);

    std::string line;
    while (true) {
        std::cout << std::endl << "Enter postal code (ddd-dddd) or q to quit: ";

        if (!std::getline(std::cin, line)) {
            break; // EOF / Ctrl+D
        }

        const std::string_view trimmed = trim_ascii_whitespace(line);
        if (trimmed.empty()) {
            continue;
        }

        if (trimmed == "q" || trimmed == "Q") {
            break;
        }

        if (!is_valid_postal_input(trimmed)) {
            std::cout << "Invalid format. Expected ddd-dddd (e.g., 060-0000).\n";
            continue;
        }

        const std::string normalized = normalize_postal_code(trimmed);
        lookup_postal_code(db.get(), normalized);
    }

    return 0;
}