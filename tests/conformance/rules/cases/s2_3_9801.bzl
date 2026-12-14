//! case: s2_3_9801
//! doc: spec
//! section: 2.3
//! title: a current-module interface named ISerializer shadows the always-available one
//! rule: spec §2.3 (v0.361): "every other always-available name may be shadowed by local declarations under the
//!   normal name-resolution rules" — §2.2 (v0.361) states the same for a current-module declaration: "A
//!   declaration in the *current module* shadows any same-named import for bare-name purposes".
//! cites: 2.3, 2.2, 2.7, 11.2, 2.14
//! expect: run
//! output: user-int
//!   done
//! notes: Harvested from the #10244 review (r46-rev-10244-ff3/ff4, probe bctl_user_named_iserializer). The
//!   no-false-positive control: a USER interface named ISerializer is not the stdlib §2.14 surface, so the §11.2
//!   agent-surface check does not apply to it.
module Conf;
// trace: stdlib §2.14's ISerializer is one of the always-available names — §2.3's table lists it among the
// auto-imported members of `System` — and "every other always-available name may be shadowed by local declarations
// under the normal name-resolution rules"; §2.2 states the same rule for a current-module declaration: "A
// declaration in the *current module* shadows any same-named import for bare-name purposes (the import stays
// reachable by qualifier)". This file declares its own `ISerializer` in the current module, so the bare name
// ISerializer names THAT interface — one member, `method WriteInt(value: long);` — and not the thirteen-member
// stdlib surface. Impl lists the local ISerializer and declares the one member it requires, so it conforms to the
// interface it lists (§11.2: "A class implements an interface implicitly: by declaring matching public members"),
// and the call `s.WriteInt(5)` reaches the receiver's own member, which prints `user-int`; the program then prints
// `done`. MEASURED on the staging tip (ea8020407): the program compiles, runs, and prints `user-int` / `done`. The
// mutant — the same program with the local interface declaration REMOVED, so the bare name names the stdlib's
// ISerializer — was measured to be refused at Impl's declaration ("class `Impl` implements `ISerializer` but does
// not declare it (`WriteUInt`)"), so the case discriminates on the compile rc.
public interface ISerializer
  method WriteInt(value: long);
end ISerializer;
public class Impl: ISerializer
  public method WriteInt(value: long) Console.WriteLine("user-int"); end WriteInt;
end Impl;
public class Program
  public static method Main(): int
    var s: ISerializer := new Impl();
    s.WriteInt(5);
    Console.WriteLine("done");
    return 0;
  end Main;
end Program;
