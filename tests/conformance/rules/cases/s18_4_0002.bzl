//! case: s18_4_0002
//! doc: spec
//! section: 18.4
//! title: a triple-quoted string literal is not a literal form
//! rule: StringLiteral   ::= '"' StringContent* '"'
//! cites: 18.4, A.1, 18.8, 18.6
//! expect: reject
//! diagnostic: string
//! notes: Harvested from the #9954 review (rev-m02m03, probe t1, reduced to ONE error ground: the probe also
//!   carried a type error and an unknown name). A StringLiteral opens with `"` and its content holds no
//!   unescaped `"` (18.8: `\"` is the escape for a double quote), so `"""{"a":1}"""` is the empty literal
//!   `""` followed by the literal `"{"` and then `a`, `:` and `1` and a stray `}`: no expression production
//!   takes two adjacent literals, and the line is a compile error. The accepting twin is s18_4_0003,
//!   which spells the same text with escapes.
module Conf;

public class Program
  public static method Main()
    const text := """{"a":1}""";
    Console.WriteLine(text);
  end Main;
end Program;
