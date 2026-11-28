//! case: s11_2_9670
//! doc: spec
//! section: 11.2
//! title: a private same-name method of another arity does not disturb the public method that matches
//! rule: A member **matches** an interface member when it is declared `public`, has the same name, the same arity (parameter count)
//! cites: 11.2, 12.1
//! expect: run
//! stdout: 7
//! issue: 9494
//! notes: Harvested from the #9494 review (r43-rev-c224-9494, probe b_overload). IShow.Show takes one int. The
//!   private Show() has a different arity, so it is not a candidate; the public Show(x: int) has the same
//!   name, arity, parameter type and return type, so it is the witness. Call(c, 7) dispatches to it and
//!   returns x, 7. A private Show() answering instead would print 0.
module Conf;

public interface IShow
  method Show(x: int): int;
end IShow;

public class C: IShow
  private method Show(): int => 0;
  public method Show(x: int): int => x;
end C;

public class Program
  public static method Call(s: IShow, v: int): int
    return s.Show(v);
  end Call;

  public static method Main()
    var c := new C();
    Console.WriteLine(Call(c, 7));
  end Main;
end Program;
