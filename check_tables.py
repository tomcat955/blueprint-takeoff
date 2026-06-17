import sqlite3
conn = sqlite3.connect(r"C:\Users\User\quoting\corrections_data.db")
c = conn.cursor()
c.execute("SELECT name FROM sqlite_master WHERE type='table'")
tables = [r[0] for r in c.fetchall()]
print("Tables:", tables)

if "ocr_corrections" in tables:
    c.execute("SELECT COUNT(*) FROM ocr_corrections")
    print("Corrections count:", c.fetchone()[0])
else:
    print("ocr_corrections table not found - corrections may not have been saved yet")
conn.close()











