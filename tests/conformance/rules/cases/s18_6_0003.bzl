//! case: s18_6_0003
//! doc: spec
//! section: 18.6
//! title: a verbatim string ending in an escaped quote followed by its closing quote is one literal
//! rule: Inside a verbatim string, `""` produces a single `"`.
//! cites: 18.6, 18.7, 18.4
//! expect: run
//! output: She said "hi"
//!   x "She said "hi""
//!   ab
//! notes: Harvested from the #9954 review (rev-m02m03, probe t5_verbatim_ok); admitting twin of s18_4_0002.
//!   `@"She said ""hi"""` ends in THREE consecutive quotes: the escaped `""` and the closing `"`. That
//!   sequence must not be read as an opening triple-quote form. Line 2 is the `$@` form, whose literal
//!   text is `x "` then the hole then `"`. Line 3 joins the empty string literal with "a" and "b".
module Conf;

public class Program
  public static method Main()
    const a := @"She said ""hi""";
    var b := $@"x ""{a}""";
    const c := "";
    var d := "a" + c + "b";
    Console.WriteLine(a);
    Console.WriteLine(b);
    Console.WriteLine(c + d);
  end Main;
end Program;
