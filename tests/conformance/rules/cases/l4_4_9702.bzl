//! case: l4_4_9702
//! doc: stdlib
//! section: 4.4
//! title: an Array<Enum?> built with a null fill holds null in every slot
//! rule: Count = size, every slot = fill (#1375);
//! cites: 4.4, 7.2
//! expect: run
//! stdout: True
//! notes: Harvested from rev-m121 (c2). The source looped 100 times for a leak hunt the corpus runner does
//!   not decide; one pass is kept. The enum is a byte enum: its nullable slot is wider than its
//!   payload.
module Conf;
// trace: Every slot = fill = null, so a[2] is null: True.
public enum Prio: byte
  Low, High;
end Prio;
public class Program
  public static method Main(): int
    using var a := new Array<Prio?>(3, null);
    Console.WriteLine(a[2] is null);
    return 0;
  end Main;
end Program;
