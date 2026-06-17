import sqlite3

conn = sqlite3.connect(r"C:\Users\User\quoting\corrections_data.db")
c = conn.cursor()

# Get column info for takeoff_items
c.execute("PRAGMA table_info(takeoff_items)")
print("=== takeoff_items columns ===")
for col in c.fetchall():
    print(f"  {col[1]} ({col[2]})")

# Sample data
c.execute("SELECT * FROM takeoff_items LIMIT 3")
rows = c.fetchall()
if rows:
    print(f"\n=== Sample data (first 3 rows) ===")
    for row in rows:
        print(row)

conn.close()











