//! case: s5_1_9930
//! doc: spec
//! section: 5.1
//! title: a Dictionary entry (a record) does not implicitly convert to an int local
//! rule: A value of one type implicitly converts to another when no programmer-visible information is
//!   lost
//! cites: 5.1, 21.4
//! expect: reject
//! diagnostic: implicitly
//! issue: 9975
//! notes: Harvested from the #9975 review (rev-c16m16m25). The element of a Dictionary<string, int>
//!   loop is a DictionaryEntry<string, int> record (stdlib 4.8), and 5.1's tables list no conversion
//!   from a record to int (the reference-conversion rows cover Object, interfaces and base classes
//!   only). The remedy the diagnostic should offer is `e.Value`. Admitting twin: s5_1_9932.
module Conf;
// trace: d yields DictionaryEntry<string, int> (a record); `var n: int := e` needs a record-to-int
// trace: conversion, which no row of 5.1 gives, so the declaration is rejected

public class Program
  public static method Main()
    var d := new Dictionary<string, int>();
    d["a"] := 1;
    for var e in d do
      var n: int := e;
      Console.WriteLine(n);
    end for;
  end Main;
end Program;
