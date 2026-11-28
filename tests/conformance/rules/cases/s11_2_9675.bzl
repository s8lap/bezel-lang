//! case: s11_2_9675
//! doc: spec
//! section: 11.2
//! title: a public method is a witness for an interface member
//! rule: A member **matches** an interface member when it is declared `public`, has the same name, the same arity (parameter count)
//! cites: 11.2
//! expect: run
//! stdout: 0
//! issue: 9494
//! notes: Harvested from the #9494 review (r43-rev-c224-9494, probe e_prot, accepting twin). Identical to
//!   s11_2_9674 except that Show is public, so it matches IShow.Show and Call returns the body's 0.
module Conf;

public interface IShow
  method Show(): int;
end IShow;

public class C: IShow
  public method Show(): int => 0;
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
