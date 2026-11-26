//! case: l2_4_9925
//! doc: stdlib
//! section: 2.4
//! title: every declared Environment member reads and writes as declared
//! rule: public static method GetInt(name: string): int?;
//! cites: 2.4
//! expect: run
//! output: True
//!   True
//!   True
//!   True
//!   5
//!   5
//!   True
//!   True
//!   True
//! issue: 9385
module Conf;

public class Program
  public static method Main()
    Console.WriteLine(Environment.NewLine.Length > 0);
    Console.WriteLine(Environment.MachineName.Length > 0);
    Console.WriteLine(Environment.OSVersion.Length > 0);
    Console.WriteLine(Environment.ProcessorCount > 0);
    Environment.Set("BZ_H29_K", "5");
    Console.WriteLine(Environment.Get("BZ_H29_K") ?? "<null>");
    Console.WriteLine(Environment.GetInt("BZ_H29_K") ?? -1);
    Environment.Set("BZ_H29_B", "TRUE");
    Console.WriteLine(Environment.GetBool("BZ_H29_B") ?? false);
    using var vars := Environment.Variables();
    Console.WriteLine(vars.Count > 0);
    Environment.Set("BZ_H29_K", null);
    Console.WriteLine(Environment.Get("BZ_H29_K") = null);
  end Main;
end Program;
