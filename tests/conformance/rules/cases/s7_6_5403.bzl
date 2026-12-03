//! case: s7_6_5403
//! doc: spec
//! section: 7.6
//! title: a nested `?(` call in the arguments of an outer `?(` call is evaluated when both are non-null
//! rule: the function-valued operand is evaluated first, and when it is null the
//!   invocation does not occur and the argument expressions are not evaluated
//! cites: 7.5
//! expect: run
//! output: 21480
//! issue: 10262
//! notes: Both h and g are non-null, so every argument is evaluated. With L = the digit
//!   count of i (1 for i < 10, 2 for i < 100, 3 otherwise): a = "a" + i has length 1 + L,
//!   b = g("b" + i) = "b" + i + "x" has length 2 + L, so h returns (1 + L) + i + (2 + L)
//!   = 3 + 2L + i. Summed over 0..<200: 3*200 + 2*(10*1 + 90*2 + 100*3) + 19900 = 600 +
//!   980 + 19900 = 21480.
module P;
class Program
  public static method Main(): int
    var acc := 0;
    var h: ((string, int, string) -> int)? := lambda(a: string, n: int, b: string): int => a.Length + n + b.Length;
    var g: ((string) -> string)? := lambda(s: string): string => s + "x";
    for var i in 0..<200 do
      acc := acc + (h?("a" + i.ToString(), i, g?("b" + i.ToString()) ?? "") ?? 0);
    end for;
    Console.WriteLine(acc);
    return 0;
  end Main;
end Program;
