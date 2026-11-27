//! case: s28_9_9813
//! doc: spec
//! section: 28.9
//! title: a closure over a record's string, stored into a class field, outlives the record
//!   local
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 9.4, 28.14
//! expect: run
//! stdout: 211
//! notes: Harvested from the #9682 review (r43-rev-c169-9682, probe
//!   p08_sibling_closure_stored). A record is a value, so reading its string field or
//!   calling a member over it copies the string reference out; the runtime keeps the
//!   string alive after the record local is gone (28.9). Leak-only on the base (output
//!   unchanged); it guards the new release arming for a record local against a premature
//!   free. Trace: Use returns K = 1 for 200 iterations (200); the stored closure reads V
//!   of the last box, "abcdefgh199" (11): 211.
module Conf; import System;
public class Holder
  public Kept: Box? := null;
  public S: string := "";
  public F: () -> int := lambda() => 0;

end Holder;
public record Box(V: string, K: int)
  public method Mk(): () -> int => lambda() => V.Length;
  public method Use(h: Holder): int
    h.F := Mk();
    return K;
  end Use;
end Box;
public class Program

  public static method Main()
    using var h := new Holder();
    var l := new Array<string>();
    var i := 0;
    var total := 0;
    while i < 200 do
      var s := "abcdefgh" + i.ToString();
      var b := new Box(s, 1);
      total := total + b.Use(h);
      i := i + 1;
    end;
    total := total + h.F();
    Console.WriteLine(total);
  end Main;
end Program;
