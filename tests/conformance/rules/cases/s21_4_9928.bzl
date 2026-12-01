//! case: s21_4_9928
//! doc: spec
//! section: 21.4
//! title: an Object annotation over the chars of a string boxes each char
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1, 8.6, 4.6
//! expect: run
//! output: hi!
//!   3
//! issue: 10017
//! notes: Harvested from the #10017 review (rev-c19, probe cc03_object_for_string_source_char_box).
//!   A string iterates `char` (4.6), char is a value type, and a value type converts to Object by
//!   boxing (5.1, 8.6), so `for var c: Object in "hi!"` is admitted and binds a boxed char. Before the
//!   fix the loop bound the raw scalar as a reference (SEGV).
module Conf;
// trace: each of 'h', 'i', '!' is boxed to Object; `c is char` holds for all three so n counts 3;
// trace: c.ToString() of a boxed char is the char itself, so s accumulates "hi!"

public class Program
  public static method Main()
    var n := 0;
    var s := "";
    for var c: Object in "hi!" do
      if c is char then
        n := n + 1;
      end if;
      s := s + c.ToString();
    end for;
    Console.WriteLine(s);
    Console.WriteLine(n);
  end Main;
end Program;
