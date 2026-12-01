//! case: s1_4_0012
//! doc: spec
//! section: 1.4
//! title: contextual keywords are legal lambda parameter names and positional field names
//! rule: carry meaning only in specific syntactic positions and may also appear as identifiers in other positions.
//! cites: 1.4, B.2, A.7, A.3
//! expect: run
//! output: 10
//!   26
//!   9
//! notes: Harvested from the #9971 review (rev-m09m13, probe cand_s1_4_ctx_keywords_as_names, cut down to
//!   names B.2 tabulates with "Anywhere else"). Admitting twin of s1_4_0010 and s1_4_0011. Trace.
//!   f(1,2,3,4) = value + get + set + of = 1 + 2 + 3 + 4 = 10. g(5,6,7,8) = old + step + pure + symbol
//!   = 26. The record R(scoped, env, variadic) built as (2, 3, 4) gives r.scoped + r.env + r.variadic = 9.
module Conf;

public record R(scoped: int, env: int, variadic: int);

public class Program
  public static method Main()
    var f := lambda(value: int, get: int, set: int, of: int) => value + get + set + of;
    var g := lambda(old: int, step: int, pure: int, symbol: int) => old + step + pure + symbol;
    var r := new R(2, 3, 4);
    Console.WriteLine(f(1, 2, 3, 4));
    Console.WriteLine(g(5, 6, 7, 8));
    Console.WriteLine(r.scoped + r.env + r.variadic);
  end Main;
end Program;
