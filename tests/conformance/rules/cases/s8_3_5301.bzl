//! case: s8_3_5301
//! doc: spec
//! section: 8.3
//! title: a DictionaryEntry key hits only when Key and Value are equal and a Set deduplicates entries
//! rule: Field-by-field value equality (admissible component fields only, §9.3;
//!   otherwise no default and comparison is a compile error)
//! cites: 9.1
//! expect: run
//! output: False False True
//!   True False
//!   True False False 1
//!   1
//! issue: 10168
//! notes: DictionaryEntry is a positional record (stdlib 4.8), so equality and hash
//!   are field by field and string compares by content. k holds (a,2): probes
//!   (a,3) and (b,2) miss, (a,2) hits; the string-valued twin hits for (a,v),
//!   misses for (a,w); the Set holds one entry after adding the equal (a,2)
//!   again. The `in` operand of the original probe is dropped.
module M;
public class C
  public static method Main(): int
    var d := new Dictionary<string, int>(); d.Add("a", 2);
    var dd := new Dictionary<string, string>(); dd.Add("a", "v");
    var pDiffV := new DictionaryEntry<string, int>("a", 3);
    var pDiffK := new DictionaryEntry<string, int>("b", 2);
    var pSame := new DictionaryEntry<string, int>("a", 2);
    var sSame := new DictionaryEntry<string, string>("a", "v");
    var sDiff := new DictionaryEntry<string, string>("a", "w");
    var k := new Dictionary<DictionaryEntry<string, int>, string>();
    for var e in d do
      k.Add(e, "x");
      Console.WriteLine($"{k.ContainsKey(pDiffV)} {k.ContainsKey(pDiffK)} {k.ContainsKey(pSame)}");
    end for;
    var k2 := new Dictionary<DictionaryEntry<string, string>, int>();
    for var e in dd do
      k2.Add(e, 1);
      Console.WriteLine($"{k2.ContainsKey(sSame)} {k2.ContainsKey(sDiff)}");
    end for;
    var hs := new Set<DictionaryEntry<string, int>>();
    for var e in d do
      hs.Add(e);
      Console.WriteLine($"{hs.Contains(pSame)} {hs.Contains(pDiffV)} {hs.Contains(pDiffK)} {hs.Count}");
      hs.Add(pSame);
      Console.WriteLine($"{hs.Count}");
    end for;
    return 0;
  end Main;
end C;
