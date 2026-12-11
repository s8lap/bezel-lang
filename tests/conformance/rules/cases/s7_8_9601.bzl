//! case: s7_8_9601
//! doc: spec
//! section: 7.8
//! title: a ! call and a ?. call on Console.Out of one local write the same bytes as the dot call
//! rule: The result is the non-nullable form of the expression.
//! cites: 7.8, 7.5
//! expect: run
//! output: z
//!   z
//!   z
//! notes: Harvested from rev-m108 (s7_8_CAND3). The ?. half of the rule is the 7.5 sentence used
//!   by the two ?. cases.
module Conf;
// trace: Console.Out is non-null at run time so x! does not raise; its result is the non-nullable
//   Console.Out and WriteLine(s) writes "z". Console.Out?.WriteLine(s) performs the access:
//   "z". The dot call writes "z". Output z, z, z lines.

public class Program
  public static method Main()
    var s := $"z";
    Console.Out!.WriteLine(s);
    Console.Out?.WriteLine(s);
    Console.Out.WriteLine(s);
  end Main;
end Program;
