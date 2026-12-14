//! case: s14_5_9900
//! doc: spec
//! section: 14.5
//! title: a Dictionary<int, int> argument unifies with an IEnumerable<T> parameter at a generic method call
//! rule: a constructed parameter type `G<P1, …, Pn>` unifies component-wise and **invariantly** against an argument of the same generic type, or against the unique instantiation of `G` that the argument's type implements or extends (an `Array<int>` argument against `xs: IEnumerable<T>` binds `T` to `int`); an argument whose type reaches no instantiation of `G` makes the candidate inapplicable, and so does one whose type reaches **more than one** (a type implementing both `I<int>` and `I<string>`, against `p: I<X>`) — a non-unique instantiation is never resolved by choice (*Agreement* below); cast the argument to the intended instantiation or supply explicit type arguments;
//! cites: 14.5, 14.2, 14.1, 4.8, 4.1, 4.12
//! expect: run
//! stdout: ok
//! issue: 10721
//! notes: Harvested from the r46-rev-ff-10708 review (probe row_10721, the shape the #10721 use-after-free crashed on). A map passed
//!   to a GENERIC METHOD is the INTERSECTION the crash needs: an arity-1 receiver reuses its own T and never dangles, a map at a plain
//!   bound publishes nothing, and a map passed to a non-generic method runs no inference. Only a map at a generic method's
//!   collection-interface parameter goes through unifyArgSubst, which publishes the element type into the caller's longer-lived
//!   argument-substitution map.
//!   Trace: stdlib §4.8 declares `public class Dictionary<K, V>: ICollection<DictionaryEntry<K, V>>`; stdlib §4.1 declares
//!   `public interface ICollection<T>: IReadOnlyCollection<T>`; stdlib §4.12 declares `public interface IReadOnlyCollection<T>:
//!   IEnumerable<T>`. So the argument's type reaches exactly ONE instantiation of the parameter's constructed type G = IEnumerable<T>,
//!   namely IEnumerable<DictionaryEntry<int, int>> — one, not zero and not more than one — so the candidate is APPLICABLE and T binds
//!   to DictionaryEntry<int, int>, the CONSTRUCTED element type. The program compiles, runs, and prints ok.
//!   MEASURED: on the rejected ancestor 88e71f247 this program SEGFAULTS the compiler (rc=139, 3/3 deterministic), and on the
//!   fix-forward 9c2117aed it compiles, runs, and prints ok. The row is RED on the ancestor BY CRASHING and GREEN on the fix; the
//!   corpus runner reports a compiler crash as the case verdict `fail` ("compiler crashed (exit 139)"), so this row is what makes the
//!   crash visible to the gate. This is the crash shape the corpus could not see at all before this row: the corpus report was
//!   byte-identical (md5 a8351863b51407e8497f92b6130ca0e4) across the ancestor, the #10708 arm, and the fix-forward.
//!   The program loops 200 times so that "the program did not run" is an OBSERVATION and not a tautology: the run case's assertion is
//!   that the program RAN, and a compiling-but-not-running program would print no line at all.
module Conf;

public class Helpers
  public static method Take<T>(xs: IEnumerable<T>): int
    return 0;
  end Take;
end Helpers;

public class Program
  public static method Main(): int
    var d := new Dictionary<int, int>();
    var n := Helpers.Take(d);
    var i: int := 0;
    while i < 200 do
      Console.WriteLine("ok");
      i := i + 1;
    end while;
    return 0;
  end Main;
end Program;
