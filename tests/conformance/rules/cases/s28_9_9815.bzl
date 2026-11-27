//! case: s28_9_9815
//! doc: spec
//! section: 28.9
//! title: strings read through `this.V` in an expression getter and a block getter outlive the
//!   record local
//! rule: the type's lifetime is managed by the runtime without user involvement
//! cites: 28.9, 9.4, 9.7
//! expect: run
//! stdout: 4180
//! notes: Harvested from the #9682 review (r43-rev-c169-9682, probe p27_getter_this_v). A
//!   record is a value, so reading its string field or calling a member over it copies the
//!   string reference out; the runtime keeps the string alive after the record local is
//!   gone (28.9). Leak-only on the base (output unchanged); it guards the new release
//!   arming for a record local against a premature free. Trace: both getters return V (K >
//!   0), so the list holds each string twice: 2 * 2090 = 4180.
module Conf; import System;
public record Box(V: string, K: int)
  public property G: string => this.V;
  public property H: string
    get => do
      if K > 0 then return V; end;
      return "none";
    end;
  end H;
end Box;
public class Program
  public static method Main()
    var l := new Array<string>();
    var i := 0;
    var total := 0;
    while i < 200 do
      var s := "abcdefgh" + i.ToString();
      var b := new Box(s, 1);
      l.Add(b.G);
      l.Add(b.H);
      i := i + 1;
    end;
    for var y in l do total := total + y.Length; end;
    Console.WriteLine(total);
  end Main;
end Program;
