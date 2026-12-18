//! case: s10_5_9701
//! doc: spec
//! section: 10.5
//! title: an enum that lists an interface must provide the matching public members for every interface member
//! rule: The enum must provide matching public members for every interface member:
//! cites: 10.5, 14.2, 2.18, C
//! expect: reject
//! diagnostic: must provide matching public members
//! issue: 10694
//! notes: Harvested from the #10641/#10645 review (r46-rev-typeparam-member, probe enum_iface). The compiler ADMITTED this
//!   program until #10694's fix closed the declaration-site interface-member gap; the compiler now refuses it at the enum's
//!   declaration, and the row records the spec's verdict. The class and the record forms of the same gap were measured (both
//!   admitted then) and are left out: the class form's ground is the #10244 stack's, still under review.
module Conf;
// trace: An enum may implement one or more interfaces, the interface names appear after the underlying type following a
// colon, and the enum must provide matching public members for every interface member (10.5; Appendix C's invariant
// states the same). The enum E lists IFormattable, whose member is `method ToString(format: string): string` (stdlib
// §2.18), and E declares no member at all — an enum's generated ToString() is the Object slot's and does not fill that
// member — so the declaration does not provide the matching public member and the enum is refused at its declaration.
// The accepting twin is the same enum with `public method ToString(format: string): string` added, which was measured
// to compile and print `ok`.
public enum E: IFormattable
  A, B;
end E;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
