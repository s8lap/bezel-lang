//! case: s8_6_0025
//! doc: spec
//! section: 8.6
//! title: a record boxed by an imported module and returned as Object
//!   renders its fields in the importer
//! rule: When a value type is used where `Object` (or an interface
//!   implemented by the value type) is expected, the value is **boxed**: a
//!   heap-allocated wrapper holds the value. ... A boxed receiver's
//!   rendering borrows the box's payload for the call, exactly as an
//!   unboxed receiver's borrows the value
//! cites: 8.6, 8.5, 2.8.2
//! expect: run
//! stdout: Pt(X: 1, Y: 2)
//! notes: Harvested from rev-m39 (p_export_then_import): the
//!   export-then-import direction that works. Multi-module: lib.bzl boxes
//!   the record.
module App;
import XL4;

public class Program
  public static method Main(): int
    var o: Object := M4.MakePt();
    Console.WriteLine(o.ToString());
    return 0;
  end Main;
end Program;
