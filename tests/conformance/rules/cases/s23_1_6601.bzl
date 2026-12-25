//! case: s23_1_6601
//! doc: spec
//! section: 23.1
//! title: an auto-property's backing storage is the property's own, so a store into a copy does not reach it
//! rule: The compiler generates the backing field, and every
//!   assignment to an auto-property stores into it
//! cites: 23.1, 15.1
//! expect: run
//! stdout: pq
module Conf;
// trace: The auto-property's backing field is the property's own storage; the copy x is a separate value, so the store into x[0] does not reach it and h.Q still reads ["p","q"].

public class Holder
  public property Q: [2]string := ["p", "q"];
end Holder;

public class Program
  public static method Main()
    using var h := new Holder();
    var x := h.Q;
    x[0] := "s";
    Console.WriteLine($"{h.Q[0]}{h.Q[1]}");
  end Main;
end Program;
