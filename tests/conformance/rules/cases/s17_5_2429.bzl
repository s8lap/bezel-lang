//! case: s17_5_2429
//! doc: spec
//! section: 17.5
//! title: a DictionaryEntry operand over record keys and values compares the stored value structurally
//! rule: `x in collection` evaluates to `true` if `collection.Contains(x)` is true.
//! cites: 17.5, 9.2
//! expect: run
//! output: True
//!   False
//!   False
//! issue: 10023
//! notes: Harvested from the rev-m40 (#10023) review (probe entry_record_value, reduced to single-entry
//!   dictionaries (no iteration order); written fresh from 17.5 and stdlib 4.8)
module Conf;
// trace: d = {P(1,2): W("a",1)}. The entry of o = {P(1,2): W("a",1)} is present with a structurally equal value: True. The entry of o2 = {P(1,2): W("b",1)} has a different value: False.
// trace: The entry of o3 = {P(3,4): W("a",1)} has an absent key: False.

public record P(X: int, Y: int);
public record W(S: string, N: int);

public class Program
  public static method Main()
    var d := new Dictionary<P, W>();
    d[new P(1, 2)] := new W("a", 1);
    var o := new Dictionary<P, W>();
    o[new P(1, 2)] := new W("a", 1);
    var o2 := new Dictionary<P, W>();
    o2[new P(1, 2)] := new W("b", 1);
    var o3 := new Dictionary<P, W>();
    o3[new P(3, 4)] := new W("a", 1);
    for var e in o do
      Console.WriteLine(e in d);
    end for;
    for var e in o2 do
      Console.WriteLine(e in d);
    end for;
    for var e in o3 do
      Console.WriteLine(e in d);
    end for;
  end Main;
end Program;
