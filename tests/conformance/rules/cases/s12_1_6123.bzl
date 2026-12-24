//! case: s12_1_6123
//! doc: spec
//! section: 12.1
//! title: an override that keeps the class-parameter slot and its own in the other is admitted
//! rule: Visibility,
//!   return type, parameter types, and parameter modifiers must match the
//!   base member exactly, with one allowance: an override may declare a
//!   parameter as `T?` where the overridden member declares `T` — the same
//!   contravariant nullability widening §11.2 grants interface
//!   implementations, admitted here for the same recorded reason (the
//!   override accepts more inputs than the virtual slot promises to pass; the
//!   reasoning applies verbatim), and limited as §11.2 limits it, to a
//!   by-value parameter: a `ref`, `out` or `out owned` parameter's type
//!   matches the overridden member's exactly.
//! cites: 12.1, 14.1
//! expect: run
//! stdout: 7
//! issue: 6122
//! notes: The
//!   accepting twin of s12_1_6122: the smallest legal edit of that program
//!   moves the override's own type parameter from the base's class-parameter
//!   slot to the method's own slot, and the override then matches the base
//!   member at `K<T>` — the base clause `A<T>` substitutes the base's `S`
//!   with `T` (§14.1). §12.1 requires the parameter types to match the base
//!   member exactly (the sentence above, with its one `T?` allowance), so
//!   this override is admitted.

module Conf;

public record Pair<S, T>(A: S, B: T);

public abstract class A<S>
  public abstract method P<T>(f: Pair<S, T>): int;
end A;

public class K<T>: A<T>
  public override method P<U>(f: Pair<T, U>): int => 7;
end K;

public class Program
  public static method Main(): int
    using var k := new K<int>();
    var a: A<int> := k;
    Console.WriteLine(a.P<int>(new Pair<int, int>(1, 2)).ToString());
    return 0;
  end Main;
end Program;
