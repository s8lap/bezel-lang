//! case: s28_9_9810
//! doc: spec
//! section: 28.9
//! title: a string read through a record's getter outlives the record local
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 9.4, 9.7
//! expect: run
//! stdout: 2090
//! notes: Harvested from the #9682 review (r43-rev-c169-9682, probe p01_getter_str_kept). A
//!   record is a value, so reading its string field or calling a member over it copies the
//!   string reference out; the runtime keeps the string alive after the record local is
//!   gone (28.9). Leak-only on the base (output unchanged); it guards the new release
//!   arming for a record local against a premature free. Trace: the list holds "abcdefgh"
//!   + i for i < 200; lengths sum to 200 * 8 + (10 * 1 + 90 * 2 + 100 * 3) = 2090.
module Conf; import System;
public class Holder
  public Kept: Box? := null;
  public S: string := "";
  public F: () -> int := lambda() => 0;

end Holder;
public record Box(V: string, K: int)
  public property G: string => V;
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
      l.Add(b.G);
      i := i + 1;
    end;
    for var x in l do total := total + x.Length; end;
    Console.WriteLine(total);
  end Main;
end Program;
