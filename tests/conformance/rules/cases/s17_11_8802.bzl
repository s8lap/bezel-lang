//! case: s17_11_8802
//! doc: spec
//! section: 17.11
//! title: default(T) as a field initializer of a generic class yields the
//!   zero value at T := bool
//! rule: `default(T)` produces the zero value of type T.
//! cites: 17.11, 22.8
//! expect: run
//! output: False
//! issue: 10453
//! notes: Harvested from the rev-m23-m24 review (corpus-candidates,
//!   m24_admit_field_default_t). Admitting twin of s22_5_8803: default(T)
//!   is the admitted initializer at a bare type-parameter field.
module Conf;
// trace: V has type T and its initializer default(T) has type T (17.11: for unconstrained T it is permitted and has type T). At T := bool, default(bool) is the zero value, false, rendered False. new Box<bool>().V reads that value.

public class Box<T>
  public V: T := default(T);
end Box;

public class Program
  public static method Main()
    var b := new Box<bool>();
    Console.WriteLine(b.V.ToString());
  end Main;
end Program;
