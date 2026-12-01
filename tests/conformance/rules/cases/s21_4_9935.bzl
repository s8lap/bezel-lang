//! case: s21_4_9935
//! doc: spec
//! section: 21.4
//! title: an Object? annotation over nullable elements is admitted
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1, 7.1
//! expect: run
//! output: a
//!   d
//!   11
//!   1
//!   d
//! issue: 10018
//! notes: Harvested from the #10018 review (rev-m31, probes p05b, p07b, p09b and p02). Admitting twin
//!   of s21_4_9930 to s21_4_9934: a nullable element converts to `Object?` (5.1, lifting), so the
//!   annotation `Object?` is accepted over an Array<string?>, an Array<int?>, the nullable Values
//!   of a Dictionary and an iterator of int?.
module Conf;
// trace: ns = ["a", null]: `x ?? "d"` prints a then d. ni = [1, null]: the non-null element adds 1
// trace: and the null one adds 10, so n = 11. Gen yields 5 then null: one null, so nulls = 1. dv
// trace: has one value, null, so `v ?? "d"` prints d. Output: a, d, 11, 1, d

public class Program
  static method Gen(): IEnumerable<int?>
    yield return 5;
    yield return null;
  end Gen;

  public static method Main()
    var ns := new Array<string?>();
    ns.Add("a");
    ns.Add(null);
    for var x: Object? in ns do
      Console.WriteLine(x ?? "d");
    end for;
    var ni := new Array<int?>();
    ni.Add(1);
    ni.Add(null);
    var n := 0;
    for var y: Object? in ni do
      if y is null then
        n := n + 10;
      else
        n := n + 1;
      end if;
    end for;
    Console.WriteLine(n);
    var nulls := 0;
    for var z: Object? in Gen() do
      if z is null then
        nulls := nulls + 1;
      end if;
    end for;
    Console.WriteLine(nulls);
    var dv := new Dictionary<string, int?>();
    dv.Add("b", null);
    for var v: Object? in dv.Values do
      Console.WriteLine(v ?? "d");
    end for;
  end Main;
end Program;
