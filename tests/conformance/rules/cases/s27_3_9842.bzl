//! case: s27_3_9842
//! doc: spec
//! section: 27.3
//! title: lambdas returned at an Object slot convert a string and an int body
//! rule: the body is typed, and its inferred return type must equal the target's return slot or
//!   implicitly convert to it
//! cites: 27.3, 5.1, 8.6
//! expect: run
//! output: hey
//!   4
//! notes: Harvested from the #9622 review (r43-rev-c134-9622, m7_return_string_obj). Any type converts
//!   to Object (5.1): the string body reaches the Object slot as the string itself and the int body is
//!   boxed (8.6), so the calls print hey and 4. The block-body variant with divergent return types of
//!   the same probe is left out.
module Conf;

public class Program
  static method A(s: string): () -> Object => lambda() => s;
  static method B(k: int): () -> Object
    return lambda() => k;
  end B;

  public static method Main()
    Console.WriteLine(A("hey")().ToString());
    Console.WriteLine(B(4)().ToString());
  end Main;
end Program;
