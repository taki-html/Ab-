import { Navigate, HashRouter as Router, Route, Routes } from 'react-router-dom';
import Navbar from './components/Navbar';
import Dashboard from './pages/Dashboard';
import Guide from './pages/Guide';
import Landing from './pages/Landing';

export default function App() {
  return (
    <Router>
      <div className="min-h-screen bg-hive-black text-hive-text flex flex-col">
        <Navbar />
        <main className="grow">
          <Routes>
            <Route path="/" element={<Landing />} />
            <Route path="/dashboard/:aba?" element={<Dashboard />} />
            <Route path="/eventos" element={<Navigate to="/dashboard/eventos" replace />} />
            <Route path="/radio" element={<Navigate to="/dashboard/sensores" replace />} />
            <Route path="/guia" element={<Guide />} />
            <Route path="*" element={
              <div className="text-center mt-20 text-hive-yellow">
                <h1 className="text-3xl font-bold">Página não encontrada</h1>
                <p className="mt-4 text-hive-text">Use o menu para voltar ao painel.</p>
              </div>
            } />
          </Routes>
        </main>
      </div>
    </Router>
  );
}
