//! case: s22_6_5001
//! doc: spec
//! section: 22.6
//! title: an unsuffixed literal beyond int's range is applicable at a nested literal's integer element type
//! rule: Collection-literal arguments. … A candidate is applicable at the
//!   position when its parameter type, after substitution, is a target the
//!   literal can have: the literal's form fits (sequence or `key: value`), an
//!   inline array's length equals the element count, and every element
//!   expression is applicable at the target's element type, a key and a value
//!   each at its own. … An unsuffixed integer literal … whose value exceeds
//!   `int`'s range … is admitted exactly where §5.1's constant narrowing
//!   admits one — at a declared integer target whose range contains it … — and
//!   it participates in overload-resolution applicability on the same terms
//!   (§22.6) …
//! cites: 22.6, 4.2, 5.1
//! expect: run
//! output: 3000000000
//!   Fu
//! notes: r49-m37-10940 corpus-candidates/r3_06_nested_array_single_candidate_accepted.bzl.
module Conf;
import System;
public class Program
  public static method F(x: Array<Array<uint>>): string
    Console.WriteLine(x[0][0]);
    return "Fu";
  end F;
  public static method Main(): int
    Console.WriteLine(F([[3000000000]]));
    return 0;
  end Main;
end Program;
