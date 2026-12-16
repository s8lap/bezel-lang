//! case: s2_7_9911
//! doc: spec
//! section: 2.7
//! title: module Domain without the System.Threading import does not reach the stdlib
//!   Domain
//! rule: every other always-available name may be shadowed by local declarations
//!   under the normal name-resolution rules, and stands in those rules where an
//!   imported bare name does
//! cites: 2.7, 2.3
//! expect: reject
//! diagnostic: Spawn
//! issue: 10720
//! notes: Domain is documented in stdlib §6 (System.Threading), a module the §2.3
//!   table does not auto-import ("All other library modules require explicit
//!   import"), so it is not an always-available bare name and the own-module name
//!   is the qualifier: Spawn is no declaration of module Domain. Admitting twin:
//!   s2_7_9912.
module Domain;
public class Program
  public static method Main(): int
    var t := Domain.Spawn(lambda() => 1);
    Console.WriteLine("domain-spawn-ok");
    return 0;
  end Main;
end Program;
