//! case: l2_14_5301
//! doc: stdlib
//! section: 2.14
//! title: a string read through IDeserializer.ReadString supports concatenation and Length
//! rule: method ReadString(): string;
//! cites: 28.9
//! expect: accept
//! issue: 10229
//! notes: ReadString returns `string`, so `t + "y"` and `.Length` are well-typed
//!   through the interface-typed receiver. Admitted on the base and tip.
module M; import System.Serialization;
public class Program
  public static method Rd(d: IDeserializer): int
    var t := d.ReadString(); var u := t + "y"; var l := u.Length;
    return 0;
  end Rd;
end Program;
