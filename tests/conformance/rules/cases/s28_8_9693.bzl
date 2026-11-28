//! case: s28_8_9693
//! doc: spec
//! section: 28.8
//! title: an if-expression over two borrowed property reads passed to an owned parameter is rejected
//! rule: When a parameter is `owned`, the caller relinquishes ownership and may not use the argument after the call
//! cites: 28.8, 28.3, 20
//! expect: reject
//! diagnostic: borrow cannot be passed
//! issue: 9384
//! notes: Harvested from the #9384 / #9399 review (r43-rev-c234-9399, probe p9384_widget: the issue's literal
//!   Widget repro, which the compiler accepted before #9399's fix). Both arms read the property W, which
//!   lends the Widget H owns, so the if expression is a borrow (20: borrowed arms meet to borrowed) and
//!   cannot be passed at the owned parameter. COVERAGE NOTE: this pins only the Widget if-of-borrows
//!   form; the issue's Console.In twin is still an internal error, so #9384 stays open.
module Conf;

public class Widget
  public N: int;

  public constructor()
    N := 1;
  end constructor;
end Widget;

public class H
  private owned w: Widget;

  public constructor()
    w := new Widget();
  end constructor;

  public property W: Widget => w;
end H;

public class Program
  public static method Take(owned r: Widget): int
    return 1;
  end Take;

  public static method Main()
    using var h := new H();
    var c := h.W.N > 0;
    Console.WriteLine(Take((if c then h.W else h.W)));
  end Main;
end Program;
