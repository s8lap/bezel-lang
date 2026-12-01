//! case: s1_4_0009
//! doc: spec
//! section: 1.4
//! title: parameter names that merely begin like a parameter modifier are ordinary identifiers
//! rule: Reserved words may not be used as identifiers
//! cites: 1.4, B.1, 22.3
//! expect: run
//! stdout: 6
//! notes: Harvested from the #9955 review (rev-m02m03, probe p14_ok_names); the admitting twin of
//!   s1_4_0005. `outer`, `reference` and `owner` are not on B.1's reserved list, so they are legal
//!   parameter names although each shares its first letters with a modifier (`out`, `ref`, `owned`). F(1, 2, 3) = 1 + 2 + 3.
module Conf;

public class Program
  public static method F(outer: int, reference: int, owner: int): int
    return outer + reference + owner;
  end F;
  public static method Main()
    Console.WriteLine(F(1, 2, 3));
  end Main;
end Program;
