//! case: s21_4_9917
//! doc: spec
//! section: 21.4
//! title: a Dictionary entry annotation with the exact DictionaryEntry type is admitted
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1
//! expect: run
//! stdout: 3
module Conf;
// trace: a Dictionary<string, int> yields DictionaryEntry<string, int> (stdlib 4.8); the identity
// trace: conversion applies; two entries sum to 3

public class Program
  public static method Main()
    var d := new Dictionary<string, int>();
    d["a"] := 1;
    d["b"] := 2;
    var s := 0;
    for var e: DictionaryEntry<string, int> in d do
      s := s + e.Value;
    end;
    Console.WriteLine(s);
  end Main;
end Program;
