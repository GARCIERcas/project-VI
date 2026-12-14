/* Own inert Windows fixture. No Windows API calls or external inputs. */
__declspec(dllexport) unsigned ViFixtureAdd(unsigned left, unsigned right) {
    return left + right;
}
