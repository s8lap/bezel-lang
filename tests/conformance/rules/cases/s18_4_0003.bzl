//! case: s18_4_0003
//! doc: spec
//! section: 18.4
//! title: the text a triple-quoted literal would hold is written with escaped quotes
//! rule: StringLiteral   ::= '"' StringContent* '"'
//! cites: 18.4, A.1, 18.8
//! expect: run
//! stdout: {"a":1}
//! notes: Accepting twin of s18_4_0002 (harvested from the #9954 review, rev-m02m03, probe t1): the same
//!   text spelled as one literal, `\"` being the double-quote escape of 18.8.
module Conf;

public class Program
  public static method Main()
    const text := "{\"a\":1}";
    Console.WriteLine(text);
  end Main;
end Program;
