//! case: s21_4_9932
//! doc: spec
//! section: 21.4
//! title: an Object annotation over the nullable values of a Dictionary is rejected
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1, 7.1
//! expect: reject
//! diagnostic: is nullable but the target type is non-nullable
//! issue: 10018
//! notes: Harvested from the #10018 review (rev-m31, probe p07_dict_values_reject). The source is the Values of a Dictionary<string, int?>. The element is nullable and the
//!   annotation `Object` is not, so 21.4 (the annotation must be implicitly convertible from the
//!   element type) fails by 5.1: a nullable converts at most to Object?. Admitting twin: s21_4_9935.
module Conf;
// trace: d.Values yields int?, which converts at most to Object?, so `: Object` is rejected

public class Program
  public static method Main()
    var d := new Dictionary<string, int?>();
    d.Add("a", 1);
    d.Add("b", null);
    var n := 0;
    for var v: Object in d.Values do
      n := n + 1;
    end for;
    Console.WriteLine(n);
  end Main;
end Program;
