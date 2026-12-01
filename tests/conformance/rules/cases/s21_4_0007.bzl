//! case: s21_4_0007
//! doc: spec
//! section: 21.4
//! title: annotations over a Dictionary's Keys and Values admit the key type and a widened value type
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1
//! expect: run
//! output: a
//!   1
//! notes: Admitting twin of s21_4_0005 and s21_4_0006, from the #9933 review (probe
//!   twin_dict_entry_annotations_admitted). The elements of d.Keys are the keys (string) and of d.Values the
//!   values (int); a string annotation matches, and a long annotation is implicitly convertible from int
//!   (5.1: int converts to long). One entry, so no iteration order is involved. Lines: the key, the value.
module Conf;

public class Program
  public static method Main()
    var d := new Dictionary<string, int>();
    d["a"] := 1;
    for var k: string in d.Keys do
      Console.WriteLine(k);
    end for;
    for var v: long in d.Values do
      Console.WriteLine(v);
    end for;
  end Main;
end Program;
