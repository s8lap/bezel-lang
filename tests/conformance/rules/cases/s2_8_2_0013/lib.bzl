module LI2;

public interface IK<T>
  property [i: int]: T get; end;
end IK;

public class CK: IK<string>
  private _v: string := "abc";

  public property [i: int]: string
    get => _v;
  end;
end CK;
