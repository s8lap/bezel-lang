//! case: s28_3_7_9970
//! doc: spec
//! section: 28.3.7
//! title: a local is owned for the closure rule when the body fills it as an out owned recipient
//! rule: An owned local is, for this rule, one that its declaring body gives an owned value
//!   anywhere
//! expect: reject
//! diagnostic: captured owned binding
//! notes: The only owned value the body gives `o` arrives through `out o`.
module Conf;
import System;
public class Item
  public V: int;
  public constructor(v: int) V := v; end constructor;
end Item;
public class Program
  public static method Fill(out owned x: Item?): bool
    x := new Item(7);
    return true;
  end Fill;
  public static method Main(): int
    var o: Item? := null;
    var f := lambda() => do o := null; end;
    if Program.Fill(out o) then Console.WriteLine("filled"); end if;
    f();
    return 0;
  end Main;
end Program;
