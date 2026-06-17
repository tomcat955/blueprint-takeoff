import sqlite3

conn = sqlite3.connect(r"C:\Users\User\quoting\corrections_data.db")
conn.row_factory = sqlite3.Row
c = conn.cursor()

# Check takeoff items
c.execute("""
    SELECT id, page_id, kind, designation, length_in, qty, notes
    FROM takeoff_items 
    ORDER BY id DESC
""")

print("=== ALL TAKEOFF ITEMS ===\n")
items = c.fetchall()
for row in items:
    feet = int(row['length_in']) // 12
    inches = int(row['length_in']) % 12
    print(f"ID {row['id']:3d}: {row['designation'] or '(no material)':<15} | {row['length_in']:.1f} in ({feet}'-{inches}\") | {row['kind']}")

print(f"\n=== SUMMARY ===")
print(f"Total items: {len(items)}")

# Group by designation
c.execute("""
    SELECT designation, COUNT(*) as cnt, SUM(length_in) as total_in
    FROM takeoff_items 
    GROUP BY designation
    ORDER BY total_in DESC
""")

print(f"\n=== BY DESIGNATION ===")
for row in c.fetchall():
    total_ft = row['total_in'] / 12 if row['total_in'] else 0
    print(f"  {row['designation'] or '(none)':<15}: {row['cnt']} items, {total_ft:.1f} ft total")

conn.close()
