//! case: s21_4_9933
//! doc: spec
//! section: 21.4
//! title: an Object annotation over an iterator yielding nullable int is rejected
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1, 7.1
//! expect: reject
//! diagnostic: is nullable but the target type is non-nullable
//! issue: 10018
//! notes: Harvested from the #10018 review (rev-m31, probe p09_iter_reject). The source is an iterator method returning IEnumerable<int?>. The element is nullable and the
//!   annotation `Object` is not, so 21.4 (the annotation must be implicitly convertible from the
//!   element type) fails by 5.1: a nullable converts at most to Object?. Admitting twin: s21_4_9935.
module Conf;
// trace: Gen() is an IEnumerable<int?>, whose element int? converts at most to Object?, so `: Object` is rejected

public class Program
  static method Gen(): IEnumerable<int?>
    yield return 5;
    yield return null;
  end Gen;

  public static method Main()
    var n := 0;
    for var x: Object in Gen() do
      n := n + 1;
    end for;
    Console.WriteLine(n);
  end Main;
end Program;
