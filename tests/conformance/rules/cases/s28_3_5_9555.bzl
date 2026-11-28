//! case: s28_3_5_9555
//! doc: spec
//! section: 28.3.5
//! title: user methods named like stdlib borrow members but declaring `owned` returns store into
//!   owned fields
//! rule: `owned T` over a non-mint-announcing type
//! cites: 28.3.4, 28.6
//! expect: run
//! stdout: 21
//! issue: 9695
//! notes: Harvested from the #9695 review (r43-rev-c201-9695, probe a2_user_same_names).
//!   Classification keys on the declared return, not the member name (28.3.5 row 1). Hand
//!   trace: 1+2+3+4+5+6 = 21.
module Conf;

public class Widget
  public N: int;

  public constructor()
    N := 7;
  end constructor;

  public constructor(n: int)
    N := n;
  end constructor;

  public method Dup(): owned Widget => new Widget(N);
end Widget;

public interface IMk
  method Get(): owned Widget;
  method Peek(): owned Widget;
end IMk;

public class Mk: IMk
  public constructor()
  end constructor;

  public method Get(): owned Widget => new Widget(1);
  public method Peek(): owned Widget => new Widget(2);
  public method First(): owned Widget => new Widget(3);
  public method Min(): owned Widget => new Widget(4);
  public method Pop(): owned Widget => new Widget(5);
  public method Dequeue(): owned Widget => new Widget(6);
end Mk;

public class Holder
  private owned a: Widget? := null;
  private owned b: Widget? := null;
  private owned c: Widget? := null;
  private owned d: Widget? := null;
  private owned e: Widget? := null;
  private owned f: Widget? := null;

  public constructor()
  end constructor;

  public method Run()
    using var m := new Mk();
    var i: IMk := m;
    a := i.Get();
    b := i.Peek();
    c := m.First();
    d := m.Min();
    e := m.Pop();
    f := m.Dequeue();
    Console.WriteLine(a!.N + b!.N + c!.N + d!.N + e!.N + f!.N);
  end Run;
end Holder;

public class Program
  public static method Main()
    using var h := new Holder();
    h.Run();
  end Main;
end Program;
