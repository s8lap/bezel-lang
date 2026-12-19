//! case: s14_5_9200
//! doc: spec
//! section: 14.5
//! title: an imported generic's collection-literal argument is judged against the substituted parameter
//!   type
//! rule: An argument that contributed no binding — a bare `null`, a collection literal, and the default
//!   value of an omitted optional parameter — neither blocks inference nor escapes the check: it is
//!   checked at the §22.6 applicability check against the substituted signature, like any other
//!   argument
//! cites: 14.5, 15.4, 5.1, 2.8.2
//! expect: reject
//! diagnostic: collection-literal element has a type that is not implicitly convertible
//! issue: 10821
//! notes: Harvested from rev-m125 (the #10821 review); two modules. L9001.K<T>(xs: Array<T>, y: T) is
//!   imported. The literal binds nothing, T is bound to int by the second argument, so the literal is
//!   checked against Array<int> and its string element does not convert (§5.1); §2.8.2 rule 2 makes the
//!   imported instantiation behave as the same-module one. Accepting twin: s14_5_9201.
module App;
import Lib;

public class Program
  public static method Main()
    Console.WriteLine(L9001.K(["a"], 2));
  end Main;
end Program;
