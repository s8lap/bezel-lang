//! case: s27_2_9900
//! doc: spec
//! section: 27.2
//! title: a parenthesized function type is a type in parameter, is, as and generic-argument positions
//! rule: "(" FunctionType ")"
//! cites: 27.2, A.5, 12.7
//! expect: run
//! output: True False 42
//!   True
//! notes: Harvested from the #9599 review (r43-rev-m244-9599, r1.bzl). Appendix A.5 gives `TypeNoNullable` the
//!   alternative `"(" FunctionType ")"` with or without a following `?`, so `((int) -> int)` is a type
//!   wherever a Type is written. Trace: `o` holds a lambda int to int; `o is ((int) -> int)` is true and
//!   `o is ((string) -> int)` is false (12.7); Ap(g, 21) = 42; the Array element type is the same
//!   parenthesized type, and the `as` on a matching function value yields a non-null value, so the last line
//!   is True.
module Conf;

public class Program
  public static method Ap(f: ((int) -> int), x: int): int
    return f(x);
  end Ap;

  public static method Main(): int
    var o: Object := lambda(a: int) => a + 1;
    var ok: bool := o is ((int) -> int);
    var bad: bool := o is ((string) -> int);
    var g: ((int) -> int) := lambda(a: int) => a * 2;
    var h: Array<((int) -> int)> := new Array<((int) -> int)>(1);
    Console.WriteLine($"{ok} {bad} {Program.Ap(g, 21)}");
    var c := o as ((int) -> int);
    Console.WriteLine(c <> null);
    return 0;
  end Main;
end Program;
