//! case: s14_2_9947
//! doc: spec
//! section: 14.2
//! title: a built-in Exception as the type argument of a user interface bound is refused
//! rule: `where T: IFoo` admits exactly the substitutions for which T conforms to `IFoo` per the rule above
//! cites: 14.2, 14.1
//! expect: reject
//! diagnostic: does not satisfy the constraint
//! issue: 10069
//! notes: Harvested by R44 h09 from the m59c review probe; verdict traced from the cited sentence.
module Conf;
// trace: Exception is a built-in class that lists no user interface IFoo; rule 1 fails; Wrap<Exception> names an unsatisfied where T: IFoo.

public interface IFoo
end IFoo;
public class Wrap<T> where T: IFoo
end Wrap;
public class Use
  private _w: Wrap<Exception>?;
end Use;
public class Program
  public static method Main()
    Console.WriteLine("ok");
  end Main;
end Program;
