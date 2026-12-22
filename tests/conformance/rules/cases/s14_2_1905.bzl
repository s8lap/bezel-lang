//! case: s14_2_1905
//! doc: spec
//! section: 14.2
//! title: a member of an extending interface that is missing is an error at the declaration
//! rule: Where T lists an interface that extends I, that interface's further members are owed at T's declaration, and a missing one is a compile error there
//! cites: 14.2, 11.2
//! expect: reject
//! diagnostic: IMore
//! issue: 10711
module Conf;

public interface IBase
  method A(): int;
end IBase;

public interface IMore: IBase
  method B(): int;
end IMore;

public record R(N: int): IMore
  public method A(): int => N;
end R;

public class Program
  static method Use<T>(x: T): int where T: IBase
    return x.A();
  end Use;

  public static method Main()
    Console.WriteLine(Use(new R(1)));
  end Main;
end Program;
