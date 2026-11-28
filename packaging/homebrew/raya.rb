# Homebrew formula for Raya, published in the tap riptide-compute/homebrew-tap:
#   brew install riptide-compute/tap/raya
# tool/raya_release.sh rewrites version, url and sha256 for each release.
class Raya < Formula
  desc "Programming language from Riptide: exact maths, SIMD and the CPU's matrix unit"
  homepage "https://riptidecompute.com/raya"
  version "0.3.2"
  license "BSD-3-Clause"

  on_macos do
    on_arm do
      url "https://github.com/riptide-compute/raya/releases/download/raya-0.3.2/raya-0.3.2-macos-arm64.zip"
      sha256 "a8a8920a172e20060f90024a94eb339543c09717c2cfe8659f234d8834bd12d0"
    end
  end

  def install
    libexec.install Dir["*"]
    bin.install_symlink libexec/"bin/raya"
  end

  test do
    (testpath/"hello.ray").write("void main() => print('hello from raya');\n")
    assert_equal "hello from raya", shell_output("#{bin}/raya run #{testpath}/hello.ray").strip
  end
end
