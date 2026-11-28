//! case: s11_2_9671
//! doc: spec
//! section: 11.2
//! title: an unrelated private member beside the public witness does not disturb conformance
//! rule: A member **matches** an interface member when it is declared `public`, has the same name, the same arity (parameter count)
//! cites: 11.2
//! expect: run
//! stdout: 1
//! issue: 9494
//! notes: Harvested from the #9494 review (r43-rev-c224-9494, probe g_ext). C declares the public Show(): int
//!   that matches IShow.Show, plus a private Other(): int that no interface member names. Other is not
//!   asked to match anything, so conformance holds and Call returns 1.
module Conf;

public interface IShow
  method Show(): int;
end IShow;

public class C: IShow
  public method Show(): int => 1;
  private method Other(): int => 3;
end C;

public class Program
  public static method Call(s: IShow): int
    return s.Show();
  end Call;

  public static method Main()
    var c := new C();
    Console.WriteLine(Call(c));
  end Main;
end Program;
