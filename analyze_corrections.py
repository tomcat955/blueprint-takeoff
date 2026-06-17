import sqlite3
import json

conn = sqlite3.connect(r"C:\Users\User\quoting\corrections_data.db")
conn.row_factory = sqlite3.Row
c = conn.cursor()

c.execute("SELECT * FROM ocr_corrections ORDER BY timestamp")
rows = c.fetchall()

print(f"=== OCR CORRECTIONS ANALYSIS ({len(rows)} total) ===\n")

errors_by_type = {}
total_error = 0
error_count = 0

for row in rows:
    sys_in = row['system_inches'] or 0
    correct_in = row['correct_inches'] or 0
    measured_in = row['measured_length_in'] or 0
    
    # Convert to feet-inches for readability
    def to_ft_in(inches):
        if inches <= 0:
            return "(none)"
        ft = int(inches) // 12
        inch = int(inches) % 12
        return f"{ft}'-{inch}\""
    
    print(f"--- Correction #{row['id']} ---")
    print(f"  Measured length: {measured_in:.1f} in ({to_ft_in(measured_in)})")
    print(f"  System detected: {sys_in:.1f} in ({to_ft_in(sys_in)}) \"{row['system_text'] or '(none)'}\"")
    print(f"  Correct value:   {correct_in:.1f} in ({to_ft_in(correct_in)}) \"{row['correct_text'] or '(none)'}\"")
    print(f"  Error type: {row['error_type']}")
    
    if row['user_notes']:
        print(f"  User notes: {row['user_notes']}")
    
    # Calculate error
    if sys_in > 0 and correct_in > 0:
        error = sys_in - correct_in
        error_pct = (error / correct_in) * 100 if correct_in > 0 else 0
        print(f"  OCR Error: {error:.1f} in ({error_pct:+.1f}%)")
        total_error += abs(error)
        error_count += 1
    elif sys_in == 0 and correct_in > 0:
        print(f"  OCR MISSED this dimension entirely!")
    
    # Track by error type
    etype = row['error_type'] or 'unknown'
    if etype not in errors_by_type:
        errors_by_type[etype] = []
    errors_by_type[etype].append({
        'system': sys_in,
        'correct': correct_in,
        'text': row['correct_text']
    })
    
    print()

# Summary
print("=" * 50)
print("SUMMARY")
print("=" * 50)

print(f"\nTotal corrections: {len(rows)}")
if error_count > 0:
    print(f"Average OCR error: {total_error/error_count:.1f} inches")

print(f"\nBy Error Type:")
for etype, items in sorted(errors_by_type.items(), key=lambda x: -len(x[1])):
    print(f"  {etype}: {len(items)} cases")
    # Show examples
    for item in items[:2]:
        if item['system'] > 0:
            print(f"    - OCR: {item['system']:.0f}in, Correct: {item['correct']:.0f}in \"{item['text']}\"")
        else:
            print(f"    - Missed: {item['correct']:.0f}in \"{item['text']}\"")

# Pattern analysis
print(f"\n--- PATTERN ANALYSIS ---")

# Check if OCR is consistently off by a factor
c.execute("""
    SELECT system_inches, correct_inches, correct_text 
    FROM ocr_corrections 
    WHERE system_inches > 0 AND correct_inches > 0
""")
for row in c.fetchall():
    ratio = row['system_inches'] / row['correct_inches'] if row['correct_inches'] > 0 else 0
    if abs(ratio - 12) < 0.5:
        print(f"  FEET/INCHES CONFUSION: {row['system_inches']:.0f}in vs {row['correct_inches']:.0f}in (ratio={ratio:.1f}) - \"{row['correct_text']}\"")
    elif abs(ratio - 1/12) < 0.1:
        print(f"  INCHES/FEET CONFUSION: {row['system_inches']:.0f}in vs {row['correct_inches']:.0f}in (ratio={ratio:.2f}) - \"{row['correct_text']}\"")
    elif abs(ratio - 1) > 0.1:
        print(f"  PARSING ERROR: {row['system_inches']:.0f}in vs {row['correct_inches']:.0f}in (ratio={ratio:.2f}) - \"{row['correct_text']}\"")

conn.close()
