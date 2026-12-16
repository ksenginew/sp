#pragma once

#include <sqlite3.h>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace sq {

/**
 * @brief Exception thrown when an underlying SQLite C API call fails.
 */
class SqliteError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class Statement;

/**
 * @brief RAII wrapper owning an open SQLite database connection (`sqlite3*`).
 *
 * Copying is disabled to prevent duplicate `sqlite3_close` calls on the same
 * connection handle. Moving transfers ownership safely and leaves the moved-from
 * object with a null handle.
 */
class Database {
public:
    /**
     * @brief Opens or creates a SQLite database at @p filename.
     * @param filename Path to the database file on disk, or `":memory:"` for an
     *        in-memory database.
     * @throws SqliteError if `sqlite3_open` fails.
     */
    explicit Database(const std::string& filename) {
        if (sqlite3_open_v2(filename.c_str(), &db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) != SQLITE_OK) {
            std::string msg = db_ ? sqlite3_errmsg(db_) : "failed to allocate sqlite3 handle";
            if (db_) {
                sqlite3_close(db_);
                db_ = nullptr;
            }
            throw SqliteError("sqlite3_open failed: " + msg);
        }
    }

    /**
     * @brief Closes the underlying SQLite connection if still open.
     *
     * Ensure all `Statement` objects created from this database are destroyed
     * before this destructor runs so `sqlite3_close` is not blocked by active
     * prepared statements.
     */
    ~Database() {
        if (db_) {
            sqlite3_close(db_);
        }
    }

    /// @brief Copying is deleted to enforce unique connection ownership.
    Database(const Database&) = delete;

    /// @brief Copy assignment is deleted to enforce unique connection ownership.
    Database& operator=(const Database&) = delete;

    /**
     * @brief Move constructor transferring ownership of the `sqlite3*` handle.
     * @param other Source connection; left with a null handle after the move.
     */
    Database(Database&& other) noexcept : db_(std::exchange(other.db_, nullptr)) {}

    /**
     * @brief Move assignment operator replacing any currently owned connection.
     * @param other Source connection; left with a null handle after the move.
     * @return Reference to `*this`.
     */
    Database& operator=(Database&& other) noexcept {
        if (this != &other) {
            if (db_) {
                sqlite3_close(db_);
            }
            db_ = std::exchange(other.db_, nullptr);
        }
        return *this;
    }

    /**
     * @brief Executes one or more SQL statements without parameter binding or row
     *        extraction.
     * @param sql SQL text to execute via `sqlite3_exec`.
     * @throws SqliteError if execution fails.
     */
    void exec(std::string_view sql) {
        char* err_msg = nullptr;
        std::string sql_str(sql);
        int rc = sqlite3_exec(db_, sql_str.c_str(), nullptr, nullptr, &err_msg);
        if (rc != SQLITE_OK) {
            std::string msg = err_msg ? err_msg : sqlite3_errmsg(db_);
            sqlite3_free(err_msg);
            throw SqliteError("sqlite3_exec failed: " + msg);
        }
    }

    /**
     * @brief Compiles @p sql into a reusable prepared `Statement`.
     * @param sql Parameterized or static SQL statement.
     * @return Initialized `Statement` bound to this database.
     * @throws SqliteError if compilation fails.
     */
    inline Statement prepare(std::string_view sql);

    /**
     * @brief Returns the raw SQLite connection pointer.
     * @return Underlying `sqlite3*` handle, or `nullptr` if moved-from.
     */
    sqlite3* handle() const noexcept { return db_; }

private:
    friend class Statement;
    sqlite3* db_ = nullptr;
};

/**
 * @brief RAII wrapper owning a compiled SQLite prepared statement (`sqlite3_stmt*`).
 *
 * Non-copyable and movable. Finalizes the underlying `sqlite3_stmt*` on
 * destruction so statement resources are released deterministically.
 */
class Statement {
public:
    /**
     * @brief Prepares @p sql against @p db using `sqlite3_prepare_v2`.
     * @param db Open `Database` connection.
     * @param sql SQL statement text.
     * @throws SqliteError if `sqlite3_prepare_v2` fails.
     */
    Statement(Database& db, std::string_view sql) {
        int rc = sqlite3_prepare_v2(
            db.handle(),
            sql.data(),
            static_cast<int>(sql.size()),
            &stmt_,
            nullptr
        );
        if (rc != SQLITE_OK) {
            throw SqliteError(std::string("sqlite3_prepare_v2 failed: ") + sqlite3_errmsg(db.handle()));
        }
    }

    /**
     * @brief Finalizes the prepared statement if still owned.
     */
    ~Statement() {
        if (stmt_) {
            sqlite3_finalize(stmt_);
        }
    }

    /// @brief Copying is deleted to avoid double `sqlite3_finalize` calls.
    Statement(const Statement&) = delete;

    /// @brief Copy assignment is deleted to avoid double `sqlite3_finalize` calls.
    Statement& operator=(const Statement&) = delete;

    /**
     * @brief Move constructor transferring ownership of the `sqlite3_stmt*` handle.
     * @param other Source statement; left with a null handle after the move.
     */
    Statement(Statement&& other) noexcept : stmt_(std::exchange(other.stmt_, nullptr)) {}

    /**
     * @brief Move assignment operator replacing any currently owned statement.
     * @param other Source statement; left with a null handle after the move.
     * @return Reference to `*this`.
     */
    Statement& operator=(Statement&& other) noexcept {
        if (this != &other) {
            if (stmt_) {
                sqlite3_finalize(stmt_);
            }
            stmt_ = std::exchange(other.stmt_, nullptr);
        }
        return *this;
    }

    /**
     * @brief Binds a 32-bit signed integer to a 1-based parameter slot.
     * @param index 1-based parameter index (`?`, `?1`, `:name`, etc.).
     * @param value Integer value to bind.
     * @throws SqliteError if binding fails.
     */
    void bind(int index, int value) {
        check_rc(sqlite3_bind_int(stmt_, index, value), "sqlite3_bind_int");
    }

    /**
     * @brief Binds a 64-bit signed integer to a 1-based parameter slot.
     * @param index 1-based parameter index.
     * @param value 64-bit integer value to bind.
     * @throws SqliteError if binding fails.
     */
    void bind(int index, std::int64_t value) {
        check_rc(sqlite3_bind_int64(stmt_, index, value), "sqlite3_bind_int64");
    }

    /**
     * @brief Binds a floating-point number to a 1-based parameter slot.
     * @param index 1-based parameter index.
     * @param value Floating-point value to bind.
     * @throws SqliteError if binding fails.
     */
    void bind(int index, double value) {
        check_rc(sqlite3_bind_double(stmt_, index, value), "sqlite3_bind_double");
    }

    /**
     * @brief Binds UTF-8 text to a 1-based parameter slot.
     * @param index 1-based parameter index.
     * @param value Text view to bind; copied by SQLite via `SQLITE_TRANSIENT`.
     * @throws SqliteError if binding fails.
     */
    void bind(int index, std::string_view value) {
        // SQLITE_TRANSIENT instructs SQLite to make its own internal copy of the
        // bytes so temporary strings or views cannot dangle during execution.
        check_rc(
            sqlite3_bind_text(stmt_, index, value.data(), static_cast<int>(value.size()), SQLITE_TRANSIENT),
            "sqlite3_bind_text"
        );
    }

    /**
     * @brief Binds `NULL` to a 1-based parameter slot.
     * @param index 1-based parameter index.
     * @throws SqliteError if binding fails.
     */
    void bind_null(int index) {
        check_rc(sqlite3_bind_null(stmt_, index), "sqlite3_bind_null");
    }

    /**
     * @brief Advances execution by one step.
     * @return `true` if a result row is ready (`SQLITE_ROW`), or `false` when
     *         execution finishes (`SQLITE_DONE`).
     * @throws SqliteError if `sqlite3_step` returns an error code.
     */
    bool step() {
        int rc = sqlite3_step(stmt_);
        if (rc == SQLITE_ROW) {
            return true;
        }
        if (rc == SQLITE_DONE) {
            return false;
        }
        throw SqliteError(std::string("sqlite3_step failed: ") + sqlite3_errmsg(sqlite3_db_handle(stmt_)));
    }

    /**
     * @brief Resets the prepared statement so it can be executed again.
     * @throws SqliteError if `sqlite3_reset` fails.
     */
    void reset() {
        check_rc(sqlite3_reset(stmt_), "sqlite3_reset");
    }

    /**
     * @brief Resets all bound parameter slots back to `NULL`.
     * @throws SqliteError if `sqlite3_clear_bindings` fails.
     */
    void clear_bindings() {
        check_rc(sqlite3_clear_bindings(stmt_), "sqlite3_clear_bindings");
    }

    /**
     * @brief Returns the number of columns in the current result set.
     * @return Column count (`0` for non-row-returning statements).
     */
    int column_count() const noexcept {
        return sqlite3_column_count(stmt_);
    }

    /**
     * @brief Returns the SQLite storage class for a 0-based result column.
     * @param col 0-based column index (`SQLITE_INTEGER`, `SQLITE_FLOAT`,
     *        `SQLITE_TEXT`, `SQLITE_BLOB`, or `SQLITE_NULL`).
     * @return Column type code.
     */
    int column_type(int col) const noexcept {
        return sqlite3_column_type(stmt_, col);
    }

    /**
     * @brief Reads a 0-based column as a 32-bit signed integer.
     * @param col 0-based column index.
     * @return Converted integer value.
     */
    int column_int(int col) const noexcept {
        return sqlite3_column_int(stmt_, col);
    }

    /**
     * @brief Reads a 0-based column as a 64-bit signed integer.
     * @param col 0-based column index.
     * @return Converted 64-bit integer value.
     */
    std::int64_t column_int64(int col) const noexcept {
        return sqlite3_column_int64(stmt_, col);
    }

    /**
     * @brief Reads a 0-based column as a `double`.
     * @param col 0-based column index.
     * @return Converted floating-point value.
     */
    double column_double(int col) const noexcept {
        return sqlite3_column_double(stmt_, col);
    }

    /**
     * @brief Reads a 0-based column as a `std::string`.
     * @param col 0-based column index.
     * @return Copied string contents, or an empty string if null/empty.
     */
    std::string column_text(int col) const {
        const unsigned char* text = sqlite3_column_text(stmt_, col);
        int bytes = sqlite3_column_bytes(stmt_, col);
        if (!text || bytes <= 0) {
            return {};
        }
        return std::string(reinterpret_cast<const char*>(text), static_cast<std::size_t>(bytes));
    }

    /**
     * @brief Returns the raw SQLite prepared statement pointer.
     * @return Underlying `sqlite3_stmt*` handle, or `nullptr` if moved-from.
     */
    sqlite3_stmt* handle() const noexcept { return stmt_; }

private:
    /**
     * @brief Throws `SqliteError` if @p rc is not `SQLITE_OK`.
     * @param rc SQLite return code to check.
     * @param fn_name Name of the SQLite function that produced @p rc.
     */
    static void check_rc(int rc, const char* fn_name) {
        if (rc != SQLITE_OK) {
            throw SqliteError(std::string(fn_name) + " failed with code " + std::to_string(rc));
        }
    }

    sqlite3_stmt* stmt_ = nullptr;
};

inline Statement Database::prepare(std::string_view sql) {
    return Statement(*this, sql);
}

} // namespace sq