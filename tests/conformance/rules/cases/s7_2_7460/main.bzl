//! case: s7_2_7460
//! doc: spec
//! section: 7.2
//! title: an imported linked generic with a Node<T>? and a T? field reads through the chain
//! rule: A value type wrapped in `?` is an optional: it either holds a value or `null`.
//! cites: 2.8.3, 7.4, 14.1
//! expect: run
//! output: 3
//!   2
//!   1
//!   True
//!   21
//!   9
//!   21
//! issue: 10443
//! notes: multi-module: lib.bzl declares the generic with T? fields, main.bzl imports it. Expected output is the single-module output (spec 2.8.3 rule 4: one runtime type identity per monomorphization whichever artifact emitted it). Also covers #10234 (interface dispatch through the imported layout). Harvested from the rev-m35 review (r_linked3)
module A; import L;
public class M
  public static method Main(): int
    using var t := new Tree<int>();
    t.Add(1);
    t.Add(2);
    t.Add(3);
    Console.WriteLine(t.Top());
    Console.WriteLine(t.root!.next!.value);
    Console.WriteLine(t.root!.next!.next!.value);
    Console.WriteLine(t.root!.next!.next!.next = null);
    Console.WriteLine(t.post);
    t.root!.tag := 9;
    Console.WriteLine(t.root!.tag!);
    Console.WriteLine(t.root!.post);
    return 0;
  end Main;
end M;
