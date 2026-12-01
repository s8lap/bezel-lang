//! case: s17_4_0913
//! doc: spec
//! section: 17.4
//! title: an as-target T is admitted at a class substitution reached through a call chain
//! rule: When the target is a generic type parameter, the check applies per instantiation (§3.6 rule 2):
//!   `x as T` at an inline-array or unit substitution is rejected at the instantiation site.
//! cites: 17.4, 3.6
//! expect: run
//! output: 1
//! issue: 9979
//! notes: Accepting twin of the previous case: Circle is an ordinary reference target and the object is a
//!   Circle, so the downcast succeeds and the result is 1. Harvested from the #9979 review
//!   (rev-c13m15, probe t02 shape).
module Conf;

public class Circle
end Circle;

public class Program
  public static method TryG<T>(o: Object): int
    if (o as T) = null then return 0; end;
    return 1;
  end TryG;
  public static method TryF<T>(o: Object): int
    return TryG<T>(o);
  end TryF;
  public static method Main()
    Console.WriteLine(TryF<Circle>(new Circle()));
  end Main;
end Program;
