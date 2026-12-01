//! case: s21_4_0010
//! doc: spec
//! section: 21.4
//! title: a char element widens into an int, a double and a long? annotation
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1
//! expect: run
//! output: 65
//!   True
//!   65
//!   104
//! notes: Harvested from the #9934 review (rev-c05-9934, probe for_annot_char_widening). 5.1 table: char
//!   converts to int and to double, and 5.1's nullable conversions lift T to T?. Trace. The single element
//!   char(65) as int prints 65; as double it compares equal to 65.0 (True); as long? it prints 65 (the
//!   null-coalescing default is not taken). Iterating the string "hi" with an int annotation yields the
//!   code points 104 then 105; the loop breaks after the first, so 104.
module Conf;

public class Program
  public static method Main()
    var a := new Array<char>();
    a.Add(char(65));
    for var x: int in a do Console.WriteLine(x); end for;
    for var x: double in a do Console.WriteLine(x = 65.0); end for;
    for var x: long? in a do Console.WriteLine(x ?? 0L); end for;
    for var x: int in "hi" do
      Console.WriteLine(x);
      break;
    end for;
  end Main;
end Program;
