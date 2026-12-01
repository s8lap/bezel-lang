//! case: s18_8_0004
//! doc: spec
//! section: 18.8
//! title: three escaped double quotes in a string literal are three quote characters of content
//! rule: | `\"` | Double quote |
//! cites: 18.8, 18.4, 1.5
//! expect: run
//! stdout: """
//! notes: Harvested from the #9954 review (rev-m02m03, probe t7_comment_and_char), without its char-literal
//!   line (the spec does not say whether an unescaped `"` is a legal character literal). A line comment
//!   extends to the end of the line (1.5), so the `"""` in it is not source. `"\"\"\""` is one literal
//!   whose content is three double quotes (18.8), printed as `"""`. Admitting twin of s18_4_0002.
module Conf;

public class Program
  public static method Main()
    // """ in a comment
    const d := "\"\"\"";
    Console.WriteLine(d);
  end Main;
end Program;
