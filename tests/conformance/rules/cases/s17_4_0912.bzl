//! case: s17_4_0912
//! doc: spec
//! section: 17.4
//! title: an as-target T is rejected at the unit substitution reached through a call chain
//! rule: When the target is a generic type parameter, the check applies per instantiation (§3.6 rule 2):
//!   `x as T` at an inline-array or unit substitution is rejected at the instantiation site.
//! cites: 17.4, 3.6
//! expect: reject
//! diagnostic: unit
//! issue: 9979
//! notes: §3.6 rule 2: a requirement carried by a generic body's use of its type parameter is decided at
//!   the instantiations the declaration's own instantiations form, through any chain of such
//!   declarations. TryF<()> forms TryG<()>, where `o as T` is `o as ()`, the unit target 17.4
//!   rejects. Accepting twin: the next case at Circle. Harvested from the #9979 review (rev-c13m15,
//!   probe t02).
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
    Console.WriteLine(TryF<()>(new Circle()));
  end Main;
end Program;
