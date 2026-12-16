//! case: s27_7_1_6006
//! doc: spec
//! section: 27.7.1
//! title: LinkedList.Contains over closures finds the stored closure and no other
//! rule: A lambda (closure) value equals only itself — reference equality on the closure instance.
//! cites: 4.1, 4.6, 28.9
//! expect: run
//! output: True
//!   False
//! notes: Harvested from the #10674 review (rev-m01, producer probe linkedlist_fn_contains_verdict; the producer
//!   cited §8.3, whose rule is stated in §27.7.1). Output only: the leak the fix removes is not observable in
//!   the corpus, and the single-shot leak the review measured is flaky under LeakSanitizer.
module Conf;
// trace: l holds f. A lambda equals only itself, so Contains(f) is true and Contains(g), a different closure, is false.
// WriteLine renders bool as True / False (8.5).

type Fn := () -> int;

public class Program
  public static method Main()
    using var l := new LinkedList<Fn>();
    var f := lambda() => 1;
    var g := lambda() => 2;
    l.Add(f);
    Console.WriteLine(l.Contains(f));
    Console.WriteLine(l.Contains(g));
  end Main;
end Program;
