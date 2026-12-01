//! case: s21_4_0006
//! doc: spec
//! section: 21.4
//! title: an int annotation over a Dictionary loop is rejected
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1
//! expect: reject
//! diagnostic: implicitly convertible
//! notes: Harvested from the #9933 review (rev-c05-9934, probe reject_a02, here with the plain int
//!   annotation a reader reaches for to get the VALUE). The element of a Dictionary<string, int> loop is a
//!   DictionaryEntry<string, int>, not the int value, and 5.1 has no record-to-int conversion. The loop over
//!   d.Values with an int annotation is admitted (s21_4_0007).
module Conf;

public class Program
  public static method Main()
    var d := new Dictionary<string, int>();
    d["a"] := 1;
    for var v: int in d do
      Console.WriteLine(v);
    end for;
  end Main;
end Program;
