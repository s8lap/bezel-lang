//! case: s9_2_9009
//! doc: spec
//! section: 9.2
//! title: a generic body record's declared constructor may take a strict subset of the field set
//! rule: The rule is stated for the class kind: a record's construction surface is
//!   [§9.1](#sec-positional-records)/[§9.2](#sec-body-records)'s.
//!   ... The body may contain auto-properties, methods, expression-bodied
//!   properties, constructors, and operator overloads
//!   ... Named arguments may appear in any order after positional arguments. Each
//!   supplied argument binds exactly one parameter and each parameter is bound
//!   by at most one supplied argument
//!   ... Every non-nullable field must be either:
//!   ... - assigned a value in every constructor before the constructor returns, or
//!   ... - given a field initializer at its declaration.
//! cites: 9.2, 22.5, 22.7, 7.9, 14.1
//! expect: run
//! output: p-a
//!   q-b
//!   OK
//! issue: 10282
//! notes: Harvested from the #10282 review (rev-n13's s9_2_9002). A body
//!   record's construction surface is the constructors its body DECLARES, and
//!   the spec nowhere says the declared parameter list must cover the field
//!   set: the field outside the list is still assigned, so §7.9 is satisfied.
//!   The #10282 gtest row pins the cross-module path, which the corpus
//!   harness — one file per case — cannot express.
//!   The rule field quotes the cited sentences verbatim;
//!   ` ... ` marks the join between two of them.
module Conf;
// trace: The declared constructor takes two of the three fields; the third is
// assigned in the constructor's body, so §7.9's must-initialize rule is
// satisfied for it too. §22.5 binds the two named arguments to the two
// declared parameters, one each.

public record VecConf<T>
  public a: T;
  public b: T;
  public c: T;
  public constructor(a: T, b: T)
    this.a := a;
    this.b := b;
    this.c := b;
  end constructor;
end VecConf;

public class Program
  public static method Main()
    var p := new VecConf<string>(a := "p-a", b := "p-b");
    var q := new VecConf<string>(a := "q-a", b := "q-b");
    Console.WriteLine(p.a);
    Console.WriteLine(q.b);
    if (p.a = "p-a") and (q.b = "q-b") then
      Console.WriteLine("OK");
    else
      Console.WriteLine("FAIL");
    end;
  end Main;
end Program;
