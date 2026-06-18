#ifndef DESIGNATIONRANK_H
#define DESIGNATIONRANK_H

// Relevance ranking for AISC steel-shape designations (short structured tokens
// like L2X2X1/4, HSS2X2X1/4, W12X26, 2L2X2X1/4=double angle). Shared by the
// shape-picker search (ProjectDatabase::searchShapes) and the designation
// autocomplete so both rank the CLOSEST match first instead of alphabetically.
//
// Tiers (spaced 1,000,000 apart so tie-breaks never cross them):
//   exact > prefix > group-token prefix > boundary substring > substring > fuzzy
// Tie-breaks: earlier match position, then shorter designation, then tighter
// fuzzy span. This makes "L2X2" rank single angle L2X2X1/4 (prefix) above the
// double angle 2L2X2X1/4 (substring at pos 1) automatically.

#include <QString>
#include <QStringList>
#include <QVector>
#include <algorithm>

namespace desigrank {

inline QString normalize(const QString& s)
{
    QString r = s.toUpper();
    r.remove(' ');
    r.replace('*', 'X');   // some shops type 2*2*1/4
    return r;
}

inline bool boundary(const QString& s, int i)
{
    if (i <= 0) return true;
    const QChar a = s[i - 1], b = s[i];
    if (a == 'X') return true;                    // after the X separator
    if (a.isDigit() != b.isDigit()) return true;  // digit<->letter transition
    return false;
}

inline int groupTokenLen(const QString& s)
{
    int i = 0;
    if (i < s.size() && s[i] == '2') ++i;          // leading 2 of a double angle
    while (i < s.size() && s[i].isLetter()) ++i;   // L, HSS, W, PIPE, ...
    return i;
}

// Subsequence test: returns (lastIdx - firstIdx) span, or -1 if not a subsequence.
inline int subseqSpan(const QString& cand, const QString& q, int& firstIdx)
{
    int qi = 0; firstIdx = -1; int lastIdx = -1;
    for (int i = 0; i < cand.size() && qi < q.size(); ++i) {
        if (cand[i] == q[qi]) {
            if (firstIdx < 0) firstIdx = i;
            lastIdx = i; ++qi;
        }
    }
    return (qi == q.size()) ? (lastIdx - firstIdx) : -1;
}

// Higher = better. Returns -1 for "no match" (valid scores are always positive).
// `q` must already be normalized via normalize().
inline long long score(const QString& candRaw, const QString& q)
{
    const QString cand = normalize(candRaw);
    const long long TIER = 1000000LL;
    long long base, pos = 0, span = 0;

    if (cand == q)               { base = 6 * TIER; pos = 0; }
    else if (cand.startsWith(q)) { base = 5 * TIER; pos = 0; }
    else {
        const int sub = cand.indexOf(q);
        const int gtl = groupTokenLen(cand);
        if (sub > 0 && sub == gtl)                     { base = 4 * TIER; pos = sub; }
        else if (sub >= 0 && boundary(cand, sub))      { base = 3 * TIER; pos = sub; }
        else if (sub >= 0)                             { base = 2 * TIER; pos = sub; }
        else {
            int first; const int sp = subseqSpan(cand, q, first);
            if (sp >= 0) { base = 1 * TIER; pos = first; span = sp; }
            else return -1;   // no match
        }
    }
    const long long lenDelta   = static_cast<long long>(cand.size()) - q.size();
    const long long posPenalty = qMin<long long>(pos, 50) * 1000;  // earlier match wins
    return base - posPenalty - lenDelta * 10 - span;               // then shorter, then tighter
}

// Rank a flat designation list against a query; returns up to `limit` best
// matches, closest first. Empty query -> the head of the original list.
inline QStringList rank(const QStringList& all, const QString& queryRaw, int limit = 50)
{
    const QString q = normalize(queryRaw);
    if (q.isEmpty()) return all.mid(0, limit);

    struct Scored { long long sc; QString d; };
    QVector<Scored> v;
    v.reserve(all.size());
    for (const QString& d : all) {
        const long long s = score(d, q);
        if (s < 0) continue;
        v.push_back({ s, d });
    }
    std::stable_sort(v.begin(), v.end(),
                     [](const Scored& a, const Scored& b) { return a.sc > b.sc; });

    QStringList out;
    for (int i = 0; i < v.size() && i < limit; ++i) out << v[i].d;
    return out;
}

} // namespace desigrank

#endif // DESIGNATIONRANK_H
