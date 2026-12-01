//! case: l2_15_9998
//! doc: stdlib
//! section: 2.15
//! title: a user class's own Offset and Line properties are unaffected by SerializationException's
//! rule: `SerializationException` locates the fault through its declared surface — `Offset` for the binary format, `Line`/`Column` for JSON; the other format's properties are `null` on each instance
//! cites: 2.15
//! expect: run
//! output: 5 77 5
//!   5
//!   77
//! notes: Harvested from the #9510/#9511 review (r43-rev-c307-f6json). Probe
//!   s4_user_class_own_offset. Cursor is an ordinary class that declares its own Offset and
//!   Line; they resolve to Cursor's members, as every user-declared member does. Trace: Show
//!   gives Offset 5, Line 77, this.Offset 5 -> 5 77 5; c.Offset ?? -3 is 5; c?.Line ?? -4 is
//!   77.
module Conf;

public class Cursor
  private _off: long?;
  public constructor(o: long?)
    _off := o;
  end constructor;
  public property Offset: long?
    get => _off;
  end Offset;
  public property Line: int?
    get => 77;
  end Line;
  public method Show(): string
    return $"{Offset ?? -1} {Line ?? -1} {this.Offset ?? -2}";
  end Show;
end Cursor;

public class Program
  public static method Main()
    var c := new Cursor(5);
    Console.WriteLine(c.Show());
    Console.WriteLine(c.Offset ?? -3);
    Console.WriteLine(c?.Line ?? -4);
  end Main;
end Program;
