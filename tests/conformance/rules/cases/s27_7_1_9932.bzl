//! case: s27_7_1_9932
//! doc: spec
//! section: 27.7.1
//! title: a static method reference equals itself after an aliasing generic forward
//! rule: equals every other such reference to `M`
//! cites: 27.7.1, 27.7
//! expect: run
//! stdout: 800
//! notes: Harvested from the #9592 / #9593 review (r43-rev-m252-ff1, z_alias_reassign_unbound_read).
//!   Admitting twin (green on the base too). The comparison is true (+1) while b still holds P; then b
//!   := Q and Q(1) = 3 is added: 4 per iteration, 800 over 200. The generic result is not bound to a
//!   name before the reassignment.
module Conf;

public class Program
  static method P(x: int): int => x + 1;
  static method Q(x: int): int => x + 2;
  static method GenA<T>(f: T): T
    var x := f;
    return x;
  end GenA;

  public static method Main()
    var t := 0;
    for var i in 0 ..< 200 do
      var b: (int) -> int := P;
      if GenA(b) = b then t := t + 1; end if;
      b := Q;
      t := t + b(1);
    end for;
    Console.WriteLine(t);
  end Main;
end Program;
