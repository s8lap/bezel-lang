//! case: s11_2_9673
//! doc: spec
//! section: 11.2
//! title: a public method is a witness for a generic interface's member
//! rule: A member **matches** an interface member when it is declared `public`, has the same name, the same arity (parameter count)
//! cites: 11.2, 14.2
//! expect: run
//! stdout: 4
//! issue: 9494
//! notes: Harvested from the #9494 review (r43-rev-c224-9494, probe d_generic_priv, accepting twin). Identical
//!   to s11_2_9672 except that Show is public: it has the same name, arity, parameter type T and return
//!   type, so C<T> conforms to IShow<T>. Call through IShow<int> returns the body's 4.
module Conf;

public interface IShow<T>
  method Show(x: T): int;
end IShow;

public class C<T>: IShow<T>
  public method Show(x: T): int => 4;
end C;

public class Program
  public static method Call(s: IShow<int>, v: int): int
    return s.Show(v);
  end Call;

  public static method Main()
    var c := new C<int>();
    Console.WriteLine(Call(c, 9));
  end Main;
end Program;
