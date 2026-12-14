//! case: s26_5_9905
//! doc: spec
//! section: 26.5
//! title: an extension over IEnumerable<T> supplies a member to a Dictionary<int, int> receiver
//! rule: When an extension block is declared on a generic type (e.g. `extension IEnumerable<T>`), the block-level type parameter is inferred from the receiver's type: if `x` has type `Array<int>` and `Array<int>` implements `IEnumerable<int>`, then `T` is inferred as `int`.
//! cites: 26.5, 14.5, 4.8, 4.1, 4.12
//! expect: run
//! stdout: ok
//! issue: 10721
//! notes: Harvested from the r46-rev-ff-10708 review (probe ext_binding, the SECOND publication site the #10721 use-after-free reached). This is
//!   the only one of the three #10721 shapes with NO regression row of any kind in the tree: the fix-forward's second crash was in
//!   collectFreeVarBinding, which binds an extension block's free variable to matchedAncestor->genericArgs[i] — the ELEMENT for an
//!   arity-2 map receiver — and that element was walk-local, so the binding dangled. The tree pins NEITHER that site NOR its shape.
//!   Trace: stdlib §4.8 declares `public class Dictionary<K, V>: ICollection<DictionaryEntry<K, V>>`; stdlib §4.1 declares
//!   `public interface ICollection<T>: IReadOnlyCollection<T>`; stdlib §4.12 declares `public interface IReadOnlyCollection<T>:
//!   IEnumerable<T>`. So Dictionary<int, int> implements IEnumerable<DictionaryEntry<int, int>> and reaches that instantiation of the
//!   extension head, and §26.5 rule 2 infers the block-level T from the receiver's type — T is DictionaryEntry<int, int>, the CONSTRUCTED
//!   element type, not int and not the key type. The extension member is therefore found on the map receiver and the call is admitted,
//!   so the program compiles, runs, and prints ok.
//!   MEASURED: on the rejected ancestor 88e71f247 this program SEGFAULTS the compiler (rc=139, exit 139), and on the fix-forward
//!   9c2117aed it compiles, runs, and prints ok. The row is RED on the ancestor BY CRASHING and GREEN on the fix — the corpus runner
//!   reports a compiler crash as the case verdict `fail` ("compiler crashed (exit 139)"), so this row is what makes the crash visible
//!   to the gate. Under the reviewer's ASan compilers the ancestor reports 1 heap-use-after-free on this program and the fix-forward
//!   reports 0 errors.
module Conf;

public extension IEnumerable<T>
  public method FirstOrDefault(): T
    var z := default(T);
    return z;
  end FirstOrDefault;
end extension;

public class Program
  public static method Main(): int
    var d := new Dictionary<int, int>();
    var e := d.FirstOrDefault();
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
